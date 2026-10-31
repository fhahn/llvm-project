//===- SLPVPlan.cpp - SLP vectorization of store bundles via VPlan --------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Vectorizes the bundles of consecutive stores formed by SLPVectorizerPass with
// a VPlan instead of the SLP tree, if they are supported (see
// getVPlanInsertPoint), taking the same decisions as legacy SLP there. The
// other bundles are left to legacy SLP.
//
// The plan of a bundle is a consecutive vector load of the stored values, or a
// BuildVector of them, or a Broadcast of a splat like legacy SLP's gathers,
// stored by a consecutive vector store. It is costed with VPlan's recipe costs
// against the scalars it replaces and executed at the last store.
//
//===----------------------------------------------------------------------===//

#include "SLPVPlan.h"
#include "../LoopVectorizationPlanner.h"
#include "../VPlan.h"
#include "../VPlanHelpers.h"
#include "../VPlanPatternMatch.h"
#include "../VPlanTransforms.h"
#include "../VPlanUtils.h"
#include "../VPlanVerifier.h"
#include "../VectorizeOptions.h"
#include "SLPCostAnalysis.h"
#include "SLPTypeUtils.h"
#include "SLPUtils.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVectorExtras.h"
#include "llvm/Analysis/LoopAccessAnalysis.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/OptimizationRemarkEmitter.h"
#include "llvm/Analysis/TargetFolder.h"
#include "llvm/Analysis/TargetTransformInfo.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/Analysis/VectorUtils.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"

using namespace llvm;
using namespace llvm::slpvectorizer;
using namespace llvm::VPlanPatternMatch;

namespace {

/// Vectorizes a bundle of consecutive stores, building, costing and executing a
/// VPlan for it.
class StoreBundleVectorizer {
  const VectorizeOptions &Opts;
  const TargetTransformInfo &TTI;
  const TargetLibraryInfo &TLI;
  ScalarEvolution &SE;
  const LoopInfo &LI;
  OptimizationRemarkEmitter &ORE;
  const DataLayout &DL;
  TTI::TargetCostKind CostKind;

  /// The stores of the bundle, sorted by address.
  ArrayRef<StoreInst *> Stores;

  /// The loads of the stored values, if loaded as a vector.
  SmallVector<LoadInst *> Loads;

  /// The instruction to emit the plan before, which VPlan does not model.
  Instruction *InsertPt;

  /// Returns true if legacy SLP accepts the tree storing \p Vec, applying its
  /// rules besides the cost, and sets \p TreeSize to the size it reports to the
  /// driver for the tree. Mirrors legacy SLP purely for the same decisions.
  bool isAcceptedByLegacySLP(const VPRecipeBase &Vec, unsigned &TreeSize) const;

  /// Returns true if legacy SLP keeps the loaded vector live over a call
  /// between the load and the store of the last lane.
  bool isLoadedVectorLiveOverCall() const;

  /// Returns the cost of \p Plan minus the cost of the scalars it replaces.
  InstructionCost getCost(VPlan &Plan) const;

  /// Executes \p Plan and appends the inserts and shuffles of the gathers to
  /// \p Gathers.
  void execute(VPlan &Plan, SmallVectorImpl<Instruction *> &Gathers) const;

public:
  StoreBundleVectorizer(ArrayRef<StoreInst *> Stores, Instruction *InsertPt,
                        const VectorizeOptions &Opts,
                        const TargetTransformInfo &TTI,
                        const TargetLibraryInfo &TLI, ScalarEvolution &SE,
                        const LoopInfo &LI, OptimizationRemarkEmitter &ORE)
      : Opts(Opts), TTI(TTI), TLI(TLI), SE(SE), LI(LI), ORE(ORE),
        DL(Stores.front()->getDataLayout()),
        CostKind(getSLPCostKind(Stores.front()->getFunction())), Stores(Stores),
        InsertPt(InsertPt) {
    if (isa<LoadInst>(Stores.front()->getValueOperand()))
      Loads = map_to_vector(Stores, [](StoreInst *SI) {
        return cast<LoadInst>(SI->getValueOperand());
      });
  }

  /// Vectorizes the bundle, see vectorizeStoreChainWithVPlan.
  bool vectorize(unsigned &TreeSize, SmallVectorImpl<Instruction *> &Gathers);
};

} // namespace

/// Returns the cost of the scalar loads or stores \p Accesses with the address
/// computations they need, and the cost of the address computations their
/// vector access of \p VecTy keeps, like legacy SLP.
static std::pair<InstructionCost, InstructionCost>
getAccessCosts(ArrayRef<Value *> Accesses, VectorType *VecTy,
               const TargetTransformInfo &TTI, TTI::TargetCostKind CostKind) {
  Type *ScalarTy = VecTy->getElementType();
  unsigned Opcode = cast<Instruction>(Accesses.front())->getOpcode();
  SmallVector<Value *> Ptrs = map_to_vector(
      Accesses, [](Value *V) { return getLoadStorePointerOperand(V); });
  auto [ScalarCost, VecCost] = getGEPCosts(TTI, Ptrs, Ptrs.front(), Opcode,
                                           CostKind, ScalarTy, VecTy);
  // With the operand info of the stored value, or of the address of a load.
  for (Value *V : Accesses) {
    auto *I = cast<Instruction>(V);
    ScalarCost += TTI.getMemoryOpCost(
        Opcode, ScalarTy, getLoadStoreAlignment(I), getLoadStoreAddressSpace(I),
        CostKind, TTI::getOperandInfo(I->getOperand(0)), I);
  }
  return {ScalarCost, VecCost};
}

/// Returns true if legacy SLP loads \p Vals, the values stored by a bundle, as
/// a single consecutive vector: simple loads of consecutive addresses in lane
/// order, used only by the stores. Leave the other loads to legacy SLP for now,
/// which may load them in other orders, with strided or masked loads, or keep
/// them for their other users.
static bool areConsecutiveLoads(ArrayRef<Value *> Vals, const DataLayout &DL,
                                ScalarEvolution &SE) {
  if (!all_of(Vals, [](Value *V) {
        auto *L = dyn_cast<LoadInst>(V);
        return L && L->isSimple() && L->hasOneUse();
      }))
    return false;
  for (auto [A, B] : zip(Vals, drop_begin(Vals)))
    if (!isConsecutiveAccess(A, B, DL, SE))
      return false;
  return true;
}

/// Returns true if VPlan supports \p Stores: consecutive stores of a scalar
/// type without padding, in full vectors or a power-of-2 number, whose stored
/// values legacy SLP gathers into a single node, as none of them is an
/// instruction, or loads as a single vector.
static bool isSupported(ArrayRef<StoreInst *> Stores,
                        const TargetTransformInfo &TTI, ScalarEvolution &SE) {
  const DataLayout &DL = Stores.front()->getDataLayout();
  SmallVector<Value *> Vals =
      map_to_vector(Stores, [](StoreInst *S) { return S->getValueOperand(); });
  if (any_of(Vals, IsaPred<Instruction>) && !areConsecutiveLoads(Vals, DL, SE))
    return false;
  // Leave to legacy SLP for now: repeated values other than constants, unless
  // all values are the same, which it may insert once and shuffle
  // (tryToFindDuplicates), and a single value other than a constant outside of
  // lane 0, which it may insert into lane 0 and permute (getReorderingData).
  SmallVector<Value *> NonConsts(
      make_filter_range(Vals, [](Value *V) { return !isConstant(V); }));
  SmallPtrSet<Value *, 8> UniqueNonConsts(from_range, NonConsts);
  if (!all_equal(Vals) && (UniqueNonConsts.size() != NonConsts.size() ||
                           (NonConsts.size() == 1 && isConstant(Vals.front()))))
    return false;
  // Vector elements are bit-packed, so the scalar type must have no padding.
  Type *ScalarTy = Stores.front()->getValueOperand()->getType();
  if (ScalarTy->isVectorTy() || hasIrregularType(ScalarTy, DL) ||
      !hasFullVectorsOrPowerOf2(TTI, ScalarTy, Stores.size(), /*ReVec=*/false))
    return false;
  for (auto [A, B] : zip(Stores, drop_begin(Stores)))
    if (!isConsecutiveAccess(A, B, DL, SE))
      return false;
  return true;
}

/// Returns the first and the last of \p Stores, stores of one block. Walks from
/// lane 0 in both directions instead of comparing positions, which would
/// renumber the block after the vector code of each bundle.
static std::pair<Instruction *, Instruction *>
getFirstAndLast(ArrayRef<StoreInst *> Stores) {
  Instruction *First = Stores.front(), *Last = First;
  BasicBlock *BB = First->getParent();
  assert(all_of(Stores, [&](StoreInst *S) { return S->getParent() == BB; }) &&
         "Expected stores of one block");
  SmallPtrSet<Instruction *, 8> Remaining(from_range, drop_begin(Stores));
  for (auto Up = First->getIterator(), Down = Up; !Remaining.empty();) {
    if (Up != BB->begin() && Remaining.erase(&*--Up))
      First = &*Up;
    if (!Down->isTerminator() && Remaining.erase(&*++Down))
      Last = &*Down;
  }
  return {First, Last};
}

/// Returns the last of \p Stores, to emit the plan before, if no instruction
/// needs to move for it, else nullptr.
static Instruction *getInsertPoint(ArrayRef<StoreInst *> Stores) {
  // The vector store replaces the stores at the last one, if no other
  // instruction between them accesses memory or may not transfer execution to
  // its successor, which is also where legacy SLP's scheduler places it. It
  // sinks the loads of the stored values to the vector store too, if they are
  // in its block and no other instruction from the first of them accesses
  // memory. Leave the bundles that need instructions to move to legacy SLP.
  auto [First, Last] = getFirstAndLast(Stores);
  SmallPtrSet<Instruction *, 8> InBundle(from_range, Stores);
  SmallPtrSet<Value *, 8> Loads;
  if (isa<LoadInst>(Stores.front()->getValueOperand()))
    Loads.insert_range(map_range(
        Stores, [](StoreInst *S) { return S->getValueOperand(); }));
  for (Instruction &I :
       make_range(std::next(First->getIterator()), Last->getIterator()))
    if (!InBundle.contains(&I) && !Loads.erase(&I) &&
        (I.mayReadOrWriteMemory() ||
         !isGuaranteedToTransferExecutionToSuccessor(&I)))
      return nullptr;
  for (auto It = First->getIterator(); !Loads.empty();) {
    if (It == First->getParent()->begin())
      return nullptr;
    --It;
    if (!Loads.erase(&*It) && It->mayReadOrWriteMemory())
      return nullptr;
  }
  return Last;
}

Instruction *slpvectorizer::getVPlanInsertPoint(ArrayRef<Value *> Chain,
                                                const TargetTransformInfo &TTI,
                                                ScalarEvolution &SE) {
  SmallVector<StoreInst *> Stores = map_to_vector(Chain, CastTo<StoreInst>);
  return isSupported(Stores, TTI, SE) ? getInsertPoint(Stores) : nullptr;
}

bool StoreBundleVectorizer::isAcceptedByLegacySLP(const VPRecipeBase &Vec,
                                                  unsigned &TreeSize) const {
  // A tree of stores and the vector load of their values is not tiny and has
  // fewer vector than scalar instructions.
  if (!Loads.empty()) {
    TreeSize = 2;
    return true;
  }
  SmallVector<Value *> Vals = map_to_vector(
      Stores, [](StoreInst *SI) { return SI->getValueOperand(); });
  // A tree of stores and a gather of their values is tiny, with a tree size of
  // 1, unless the values are a splat, constants or inserted into vectors
  // already (isTreeTinyAndNotFullyVectorizable).
  auto IsInserted = [](Value *V) {
    return isa<Constant>(V) || (!V->hasNUsesOrMore(UsesLimit) &&
                                any_of(V->users(), IsaPred<InsertElementInst>));
  };
  if (Opts.slp_min_tree_size > 2 && !isSplat(Vals) &&
      !all_of(Vals, IsInserted)) {
    TreeSize = 1;
    return false;
  }
  // The stores and the gather (getCanonicalGraphSize).
  TreeSize = 2;
  // With VF 2, legacy SLP rejects trees with more vector than scalar
  // instructions: the store, a shuffle and the inserts of values other than
  // constants, none if all are Constants, e.g. globals (the inst count check
  // of getTreeCost). In a loop, it counts only the instructions left in the
  // loop, so it never rejects the tree.
  unsigned VF = Vals.size();
  if (VF != 2 || !Opts.slp_inst_count_check || CostKind == TTI::TCK_CodeSize ||
      !TTI.preferSLPInstCountCheck() || Opts.slp_threshold.value_or(0) != 0 ||
      (Opts.slp_cost_loop_trip_count != 0 &&
       LI.getLoopFor(InsertPt->getParent())))
    return true;
  bool HasShuffle = match(&Vec, m_Broadcast(m_VPValue()));
  unsigned NumInserts =
      all_of(Vals, IsaPred<Constant>) ? 0 : VF - count_if(Vals, isConstant);
  return 1 + HasShuffle + NumInserts <= VF;
}

bool StoreBundleVectorizer::isLoadedVectorLiveOverCall() const {
  // Legacy SLP scans from the store of the last lane up to its load for calls
  // clobbering the vector registers, and assumes one if they are farther apart
  // than half the scheduling budget (getSpillCost).
  unsigned Budget = Opts.slp_schedule_budget / 2;
  for (auto It = Stores.back()->getIterator();; --It) {
    auto *CB = dyn_cast<CallBase>(&*It);
    if (CB && clobbersVectorRegisters(*CB, TTI, CostKind))
      return true;
    if (&*It == Loads.back())
      return false;
    if (Budget-- == 0)
      return true;
  }
}

InstructionCost StoreBundleVectorizer::getCost(VPlan &Plan) const {
  VPCostContext CostCtx(TTI, TLI, Plan, CostKind);
  // Like legacy SLP, cost the gathers of live-ins once, as they are hoisted out
  // of loops (getGatherNodeEffectiveScale), and the other recipes per iteration
  // of the loop nest of the block (getScaleToLoopIterations).
  const Loop *L = LI.getLoopFor(InsertPt->getParent());
  uint64_t Scale = getLoopNestScale(L, SE, Opts.slp_cost_loop_trip_count);
  ElementCount VF = Plan.getSingleVF();
  InstructionCost GatherCost = 0, VecCost = 0;
  bool GathersConstantsOnly = true;
  for (VPRecipeBase &R : *Plan.getEntry()) {
    SmallVector<Value *> Gathered = vputils::getLiveInIRValues(R);
    if (Gathered.empty() ||
        !match(&R, m_CombineOr(m_BuildVector(), m_Broadcast(m_VPValue())))) {
      VecCost += R.cost(VF, CostCtx);
      continue;
    }
    GatherCost += R.cost(VF, CostCtx);
    GathersConstantsOnly &= all_of(Gathered, isConstant);
  }
  // Like legacy SLP, also cost the scalar stores and loads, with the address
  // computations they need and the vector ones keep.
  auto *VecTy = FixedVectorType::get(
      Stores.front()->getValueOperand()->getType(), Stores.size());
  auto [ScalarCost, PtrsVecCost] =
      getAccessCosts(SmallVector<Value *>(Stores), VecTy, TTI, CostKind);
  VecCost += PtrsVecCost;
  if (!Loads.empty()) {
    auto [LoadsScalarCost, LoadPtrsVecCost] =
        getAccessCosts(to_vector_of<Value *>(Loads), VecTy, TTI, CostKind);
    ScalarCost += LoadsScalarCost;
    VecCost += LoadPtrsVecCost;
  }
  // Like legacy SLP, the gathered values hoisted out of a loop with calls are
  // kept live over them, unless constant, and the loaded vector over the calls
  // before the vector store (getSpillCost).
  InstructionCost KeepLiveCost = 0;
  if ((L && L->getLoopPreheader() && !GathersConstantsOnly &&
       hasCallInLoop(*L,
                     [&](const CallBase &CB) {
                       return clobbersVectorRegisters(CB, TTI, CostKind);
                     })) ||
      (!Loads.empty() && isLoadedVectorLiveOverCall()))
    KeepLiveCost = TTI.getCostOfKeepingLiveOverCall(VecTy);
  // Like legacy SLP, scale the cost difference and the cost of keeping values
  // live separately, so that they saturate the same way.
  return GatherCost + (VecCost - ScalarCost) * Scale + KeepLiveCost * Scale;
}

void StoreBundleVectorizer::execute(
    VPlan &Plan, SmallVectorImpl<Instruction *> &Gathers) const {
  // Like legacy SLP, only fold constants, and collect the inserts and shuffles
  // of the gathers to CSE and hoist them.
  IRBuilder<TargetFolder, IRBuilderCallbackInserter> IRB(
      InsertPt->getIterator(), TargetFolder(DL),
      IRBuilderCallbackInserter([&](Instruction *I) {
        if (isa<InsertElementInst, ShuffleVectorInst>(I))
          Gathers.push_back(I);
      }));
  VPTransformState State(&TTI, Plan.getSingleVF(), /*LI=*/nullptr,
                         /*DT=*/nullptr, /*AC=*/nullptr, IRB, &Plan,
                         /*CurrentParentLoop=*/nullptr);
  // Unlike VPBasicBlock::executeRecipes, keep the debug locations of the
  // recipes as they are, like legacy SLP.
  for (VPRecipeBase &R : *Plan.getEntry()) {
    IRB.SetCurrentDebugLocation(R.getDebugLoc());
    R.execute(State);
  }
  // Like legacy SLP, the vector store, emitted last, merges the metadata and
  // the DIAssignIDs of the scalars, and the vector load it stores the metadata
  // of the scalar loads.
  auto *VecStore = cast<StoreInst>(InsertPt->getPrevNode());
  propagateMetadata(VecStore, SmallVector<Value *>(Stores));
  VecStore->mergeDIAssignID(SmallVector<const Instruction *>(Stores));
  if (!Loads.empty())
    propagateMetadata(cast<LoadInst>(VecStore->getValueOperand()),
                      to_vector_of<Value *>(Loads));
}

/// To make RUN_VPLAN_PASS print the plan before it is costed, like the loop
/// vectorizer's plans after their VF-independent optimizations.
static void printOptimizedVPlan(VPlan &) {}

bool StoreBundleVectorizer::vectorize(unsigned &TreeSize,
                                      SmallVectorImpl<Instruction *> &Gathers) {
  // Build the plan: a consecutive vector load of the stored values, else a
  // BuildVector of them, or a Broadcast of a splat of a value other than a
  // constant like legacy SLP's gathers, stored by a consecutive vector store.
  StoreInst *Lane0 = Stores.front();
  VPlan Plan(Lane0->getParent(),
             DL.getIndexType(Lane0->getPointerOperandType()));
  Plan.setName("SLP store bundle");
  Plan.getEntry()->setName("entry");
  Plan.addVF(ElementCount::getFixed(Stores.size()));
  Plan.setUF(1);
  VPBuilder Builder(Plan.getEntry());
  DebugLoc DbgLoc = Lane0->getDebugLoc();
  VPSingleDefRecipe *Vec;
  if (!Loads.empty()) {
    LoadInst *Load0 = Loads.front();
    Vec = Builder.createWidenLoad(
        *Load0, Plan.getOrAddLiveIn(Load0->getPointerOperand()),
        /*Mask=*/nullptr, /*Consecutive=*/true, VPIRMetadata(),
        Load0->getDebugLoc());
  } else {
    SmallVector<VPValue *> Vals =
        map_to_vector(Stores, [&Plan](StoreInst *S) -> VPValue * {
          return Plan.getOrAddLiveIn(S->getValueOperand());
        });
    Vec = all_equal(Vals) && !isConstant(Lane0->getValueOperand())
              ? Builder.createNaryOp(VPInstruction::Broadcast, Vals[0], DbgLoc)
              : Builder.createNaryOp(VPInstruction::BuildVector, Vals, DbgLoc);
  }
  Builder.createWidenStore(
      *Lane0, Plan.getOrAddLiveIn(Lane0->getPointerOperand()), Vec,
      /*Mask=*/nullptr, /*Consecutive=*/true, VPIRMetadata(), DbgLoc);
  assert(verifyVPlanIsValid(Plan) && "VPlan is invalid");
  RUN_VPLAN_PASS(printOptimizedVPlan, Plan);

  if (!isAcceptedByLegacySLP(*Vec, TreeSize))
    return false;
  InstructionCost Cost = getCost(Plan);
  if (Cost >= -Opts.slp_threshold.value_or(0))
    return false;
  ORE.emit(OptimizationRemark("slp-vectorizer", "StoresVectorized", Lane0)
           << "Stores SLP vectorized with cost " << ore::NV("Cost", Cost)
           << " and with tree size " << ore::NV("TreeSize", TreeSize));
  execute(Plan, Gathers);
  return true;
}

bool slpvectorizer::vectorizeStoreChainWithVPlan(
    ArrayRef<Value *> Chain, Instruction *InsertPt,
    const VectorizeOptions &Opts, const TargetTransformInfo &TTI,
    const TargetLibraryInfo &TLI, ScalarEvolution &SE, const LoopInfo &LI,
    OptimizationRemarkEmitter &ORE, unsigned &TreeSize,
    SmallVectorImpl<Instruction *> &Gathers) {
  SmallVector<StoreInst *> Stores = map_to_vector(Chain, CastTo<StoreInst>);
  StoreBundleVectorizer Vectorizer(Stores, InsertPt, Opts, TTI, TLI, SE, LI,
                                   ORE);
  return Vectorizer.vectorize(TreeSize, Gathers);
}
