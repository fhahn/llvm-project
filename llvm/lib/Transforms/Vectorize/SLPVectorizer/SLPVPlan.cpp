//===- SLPVPlan.cpp - SLP vectorization of bundles via VPlan --------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Vectorizes a bundle of root scalars with a VPlan: the roots are imported into
// a single-block plan as scalar VPInstructions, one per lane, which VPlan
// transforms then widen. Only the import and the check that the roots can move
// to the last root read the IR, apart from memory accesses: a widened access
// takes its alignment and underlying instruction from the IR access of lane 0,
// a scalar access is costed with the alignment and instruction of its IR
// access, and live-in addresses are compared by the constant offsets of their
// IR values from a common base.
//
// Everything is emitted before the last root. Transforms creating operands
// insert their recipes at the start of the block, in def-before-use order: an
// instruction is imported only once all its users are widened. Extracts follow
// the recipe they extract from.
//
//===----------------------------------------------------------------------===//

#include "SLPVPlan.h"
#include "../VPBuilder.h"
#include "../VPlan.h"
#include "../VPlanHelpers.h"
#include "../VPlanPatternMatch.h"
#include "../VPlanTransforms.h"
#include "../VPlanUtils.h"
#include "SLPUtils.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVectorExtras.h"
#include "llvm/Analysis/MemoryLocation.h"
#include "llvm/Analysis/ScalarEvolution.h"
#include "llvm/Analysis/TargetFolder.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/VectorTypeUtils.h"

using namespace llvm;
using namespace llvm::slpvectorizer;
using namespace llvm::VPlanPatternMatch;

/// Returns the first of \p Roots, instructions of one block.
static Instruction *getFirst(ArrayRef<Value *> Roots) {
  return cast<Instruction>(*min_element(Roots, [](Value *A, Value *B) {
    return cast<Instruction>(A)->comesBefore(cast<Instruction>(B));
  }));
}

/// Returns the last of \p Roots, instructions of one block.
static Instruction *getLast(ArrayRef<Value *> Roots) {
  return cast<Instruction>(*max_element(Roots, [](Value *A, Value *B) {
    return cast<Instruction>(A)->comesBefore(cast<Instruction>(B));
  }));
}

/// Returns a BuildVector of \p Lanes, or nullptr if their type cannot be the
/// element type of a vector: a vector type, or a type with padding, as the
/// lanes of vectors are bit-packed.
static VPInstruction *createBuildVector(VPBuilder &Builder,
                                        ArrayRef<VPValue *> Lanes,
                                        const DataLayout &DL) {
  Type *Ty = Lanes.front()->getScalarType();
  if (Ty->isVectorTy() || hasIrregularType(Ty, DL))
    return nullptr;
  return Builder.createNaryOp(VPInstruction::BuildVector, Lanes);
}

/// Returns the difference in bytes of the addresses \p A and \p B, of one type,
/// if it is constant.
static std::optional<APInt> getConstantDifference(VPValue *A, VPValue *B,
                                                  ScalarEvolution &SE) {
  // Stripping constant offsets is cheap, unlike constructing SCEVs, and decides
  // for live-ins with a common base.
  auto *IRA = dyn_cast<VPIRValue>(A);
  auto *IRB = dyn_cast<VPIRValue>(B);
  if (IRA && IRB) {
    const DataLayout &DL = SE.getDataLayout();
    APInt OffsetA(DL.getIndexTypeSizeInBits(IRA->getType()), 0);
    APInt OffsetB(OffsetA.getBitWidth(), 0);
    if (IRA->getValue()->stripAndAccumulateConstantOffsets(
            DL, OffsetA, /*AllowNonInbounds=*/true) ==
        IRB->getValue()->stripAndAccumulateConstantOffsets(
            DL, OffsetB, /*AllowNonInbounds=*/true))
      return OffsetA - OffsetB;
  }
  return SE.computeConstantDifference(vputils::getSCEVExprForVPValue(A, SE),
                                      vputils::getSCEVExprForVPValue(B, SE));
}

/// Returns true if the addresses of the scalar loads or stores \p MemOps are
/// consecutive in lane order: lane I accesses the address of lane 0 plus I
/// times the size of the accessed type.
static bool areConsecutive(ArrayRef<VPInstruction *> MemOps,
                           ScalarEvolution &SE) {
  auto GetAddr = [](VPInstruction *MemOp) {
    return MemOp->getOperand(MemOp->getOpcode() == Instruction::Store);
  };
  uint64_t SizeInBytes =
      SE.getDataLayout()
          .getTypeStoreSize(vputils::getLoadStoreValueType(MemOps.front()))
          .getFixedValue();
  VPValue *Addr0 = GetAddr(MemOps.front());
  for (auto [Lane, MemOp] : drop_begin(enumerate(MemOps))) {
    VPValue *Addr = GetAddr(MemOp);
    // Like legacy SLP, only compare addresses of one address space.
    if (Addr->getScalarType() != Addr0->getScalarType())
      return false;
    std::optional<APInt> Offset = getConstantDifference(Addr, Addr0, SE);
    if (!Offset || *Offset != Lane * SizeInBytes)
      return false;
  }
  return true;
}

/// Imports \p I into \p Plan like VPlan0 construction does, with its operands
/// as live-ins.
static VPInstruction *importScalar(VPBuilder &Builder, VPlan &Plan,
                                   Instruction &I) {
  SmallVector<VPValue *> Ops =
      map_to_vector(I.operands(), [&Plan](Value *Op) -> VPValue * {
        return Plan.getOrAddLiveIn(Op);
      });
  return Builder.createNaryOp(I.getOpcode(), Ops, &I, VPIRFlags(I),
                              VPIRMetadata(I), I.getDebugLoc(), "",
                              I.getType());
}

BundlePlan::BundlePlan(Function &F, ArrayRef<Value *> Roots,
                       const TargetTransformInfo &TTI,
                       const TargetLibraryInfo &TLI, ScalarEvolution &SE,
                       AAResults &AA)
    : TTI(TTI), TLI(TLI), SE(SE), BatchAA(AA), CostKind(getSLPCostKind(&F)),
      Plan(std::make_unique<VPlan>(
          F, F.getDataLayout().getIndexType(F.getContext(),
                                            /*AddressSpace=*/0))),
      Roots(Roots), InsertPt(getLast(Roots)) {
  Plan->setName("SLP bundle");
  Plan->addVF(ElementCount::getFixed(Roots.size()));
  Plan->setUF(1);
}

BundlePlan::~BundlePlan() = default;

bool BundlePlan::canExecuteAt(Instruction &I) {
  assert(isGuaranteedToTransferExecutionToSuccessor(&I) &&
         "Expected an instruction transferring execution to its successor");
  // Instructions that do not access memory and transfer execution to their
  // successor can execute at InsertPt: they execute there only if they
  // execute at their position before it.
  if (&I == InsertPt || !I.mayReadOrWriteMemory())
    return true;
  MemoryLocation Loc = MemoryLocation::get(&I);
  bool WritesMemory = I.mayWriteToMemory();
  unsigned NumAccesses = 0;
  // Walk back from InsertPt: the accesses close to it, like the stores of
  // other bundles of a chain, reach MaxMemDepDistance before a long walk.
  return all_of(make_range(std::next(InsertPt->getReverseIterator()),
                           I.getReverseIterator()),
                [&](Instruction &Between) {
                  // The roots execute after I, and canSinkRoots checks each
                  // root against the instructions after it.
                  if (!WritesMemory && is_contained(Roots, &Between))
                    return true;
                  // Not executing a sunk load only removes possible UB.
                  if (WritesMemory &&
                      !isGuaranteedToTransferExecutionToSuccessor(&Between))
                    return false;
                  // A load conflicts only with writes.
                  if (WritesMemory ? !Between.mayReadOrWriteMemory()
                                   : !Between.mayWriteToMemory())
                    return true;
                  // Like legacy SLP, assume a conflict beyond MaxMemDepDistance
                  // accesses.
                  if (++NumAccesses > MaxMemDepDistance)
                    return false;
                  ModRefInfo MR = BatchAA.getModRefInfo(&Between, Loc);
                  return WritesMemory ? isNoModRef(MR) : !isModSet(MR);
                });
}

void BundlePlan::importRoots() {
  // Import the roots like VPlan0 construction does, with their operands as
  // live-ins.
  VPBuilder Builder(Plan->getEntry());
  for (Value *Root : Roots) {
    auto *I = cast<Instruction>(Root);
    assert(!I->isVolatile() && !I->isAtomic() &&
           "Expected roots without ordering constraints");
    importScalar(Builder, *Plan, *I);
  }
}

void BundlePlan::eraseReplacedScalars(ArrayRef<VPInstruction *> Scalars) {
  VPCostContext CostCtx(TTI, TLI, *Plan, CostKind);
  for (VPInstruction *Scalar : Scalars) {
    ScalarCost += Scalar->cost(ElementCount::getFixed(1), CostCtx);
    Replaced.insert(Scalar->getUnderlyingInstr());
    Scalar->eraseFromParent();
  }
}

VPInstruction *BundlePlan::widenStores() {
  SmallVector<VPInstruction *> Stores =
      map_to_vector(*Plan->getEntry(),
                    [](VPRecipeBase &R) { return cast<VPInstruction>(&R); });
  assert(Stores.size() == Plan->getSingleVF().getFixedValue() &&
         "Expected a store per lane");
  if (!areConsecutive(Stores, SE))
    return nullptr;

  VPBuilder Builder(Plan->getEntry());
  VPInstruction *BV = createBuildVector(
      Builder,
      map_to_vector(Stores, [](VPInstruction *S) { return S->getOperand(0); }),
      Plan->getDataLayout());
  if (!BV)
    return nullptr;
  auto &Lane0 = *cast<StoreInst>(Stores.front()->getUnderlyingInstr());
  Builder.createWidenStore(Lane0, Stores.front()->getOperand(1), BV,
                           /*Mask=*/nullptr, /*Consecutive=*/true,
                           Lane0.getAlign(), vputils::getCommonMetadata(Stores),
                           Stores.front()->getDebugLoc());
  eraseReplacedScalars(Stores);
  return BV;
}

bool BundlePlan::canImport(Instruction &I) {
  auto *Load = dyn_cast<LoadInst>(&I);
  if (!(I.isBinaryOp() || (Load && Load->isSimple())))
    return false;
  if (I.getParent() != InsertPt->getParent())
    return false;
  if (!all_of(I.users(), [this](User *U) {
        return Replaced.contains(cast<Instruction>(U));
      }))
    return false;
  return canExecuteAt(I);
}

bool BundlePlan::importOperands(VPInstruction *BV) {
  if (!all_of(BV->operands(), [this](VPValue *Lane) {
        // A scalar was imported for another BuildVector of this level.
        if (isa<VPInstruction>(Lane))
          return true;
        auto *I = dyn_cast<Instruction>(Lane->getUnderlyingValue());
        return I && canImport(*I);
      }))
    return false;
  // An instruction in several lanes is imported once. Its scalar replaces all
  // uses of its live-in, keeping a single def of it in the plan.
  VPBuilder Builder(Plan->getEntry()->begin());
  for (VPValue *Lane : BV->operands())
    if (isa<VPIRValue>(Lane))
      Lane->replaceAllUsesWith(importScalar(
          Builder, *Plan, *cast<Instruction>(Lane->getLiveInIRValue())));
  return true;
}

void BundlePlan::unimportScalars() {
  // The imported scalars are the VPInstructions with an underlying
  // instruction.
  for (VPRecipeBase &R : make_early_inc_range(*Plan->getEntry())) {
    auto *Scalar = dyn_cast<VPInstruction>(&R);
    if (!Scalar || !Scalar->getUnderlyingValue())
      continue;
    Scalar->replaceAllUsesWith(
        Plan->getOrAddLiveIn(Scalar->getUnderlyingValue()));
    Scalar->eraseFromParent();
  }
}

bool BundlePlan::widenLoads(VPInstruction *BV) {
  SmallVector<VPInstruction *> Loads;
  for (VPValue *Lane : BV->operands()) {
    auto *Load = dyn_cast<VPInstruction>(Lane);
    if (!Load || Load->getOpcode() != Instruction::Load)
      return false;
    Loads.push_back(Load);
  }
  if (!areConsecutive(Loads, SE))
    return false;
  auto &Lane0 = *cast<LoadInst>(Loads.front()->getUnderlyingInstr());
  VPWidenLoadRecipe *WideLoad =
      VPBuilder(Plan->getEntry()->begin())
          .createWidenLoad(Lane0, Loads.front()->getOperand(0),
                           /*Mask=*/nullptr, /*Consecutive=*/true,
                           Lane0.getAlign(), vputils::getCommonMetadata(Loads),
                           Loads.front()->getDebugLoc());
  BV->replaceAllUsesWith(WideLoad);
  BV->eraseFromParent();
  extractRemainingUses(Loads, WideLoad);
  eraseReplacedScalars(Loads);
  return true;
}

SmallVector<VPInstruction *> BundlePlan::widenBinOps(VPInstruction *BV) {
  SmallVector<VPInstruction *> BinOps;
  for (VPValue *Lane : BV->operands()) {
    auto *BinOp = dyn_cast<VPInstruction>(Lane);
    if (!BinOp || !Instruction::isBinaryOp(BinOp->getOpcode()) ||
        (!BinOps.empty() &&
         BinOp->getOpcode() != BinOps.front()->getOpcode()) ||
        is_contained(BinOps, BinOp))
      return {};
    BinOps.push_back(BinOp);
  }
  VPInstruction *Lane0 = BinOps.front();
  VPBuilder Builder(Plan->getEntry()->begin());
  SmallVector<VPInstruction *> OperandBVs;
  for (unsigned Idx : seq(Lane0->getNumOperands())) {
    VPInstruction *OperandBV =
        createBuildVector(Builder,
                          map_to_vector(BinOps,
                                        [Idx](VPInstruction *BinOp) {
                                          return BinOp->getOperand(Idx);
                                        }),
                          Plan->getDataLayout());
    assert(OperandBV && "Expected operands of the type of the lanes of BV");
    OperandBVs.push_back(OperandBV);
  }
  auto *WideBinOp = Builder.insert(new VPWidenRecipe(
      Lane0->getOpcode(), to_vector_of<VPValue *>(OperandBVs), *Lane0,
      vputils::getCommonMetadata(BinOps), Lane0->getDebugLoc()));
  for (VPInstruction *BinOp : drop_begin(BinOps))
    WideBinOp->intersectFlags(*BinOp);
  BV->replaceAllUsesWith(WideBinOp);
  BV->eraseFromParent();
  extractRemainingUses(BinOps, WideBinOp);
  eraseReplacedScalars(BinOps);
  return OperandBVs;
}

void BundlePlan::extractRemainingUses(ArrayRef<VPInstruction *> Scalars,
                                      VPSingleDefRecipe *Widened) {
  VPBuilder Builder = VPBuilder::getToInsertAfter(Widened);
  for (auto [Lane, Scalar] : enumerate(Scalars)) {
    if (Scalar->getNumUsers() == 0)
      continue;
    VPValue *Extract = Builder.createNaryOp(
        Instruction::ExtractElement,
        {Widened, Plan->getConstantInt(Plan->getIndexType(), Lane)});
    Scalar->replaceAllUsesWith(Extract);
  }
}

void BundlePlan::foldExtracts() {
  for (VPRecipeBase &R : make_early_inc_range(*Plan->getEntry())) {
    VPValue *Vec;
    if (!match(&R, m_BuildVector()) ||
        !match(R.getOperand(0),
               m_ExtractElement(m_VPValue(Vec), m_VPValue())) ||
        !all_of(enumerate(R.operands()), [Vec](auto En) {
          return match(En.value(), m_ExtractElement(m_Specific(Vec),
                                                    m_SpecificInt(En.index())));
        }))
      continue;
    SmallVector<VPValue *> Extracts(R.operands());
    // All vectors of the plan have as many lanes as the BuildVectors.
    R.getVPSingleValue()->replaceAllUsesWith(Vec);
    R.eraseFromParent();
    for (VPValue *Extract : Extracts)
      vputils::recursivelyDeleteDeadRecipes(Extract);
  }
}

std::unique_ptr<BundlePlan> BundlePlan::create(ArrayRef<Value *> Roots,
                                               const TargetTransformInfo &TTI,
                                               const TargetLibraryInfo &TLI,
                                               ScalarEvolution &SE,
                                               AAResults &AA) {
  std::unique_ptr<BundlePlan> BP(
      new BundlePlan(*cast<Instruction>(Roots.front())->getFunction(), Roots,
                     TTI, TLI, SE, AA));
  VPlanTransforms::runPass(
      "importRoots", [&](VPlan &) { BP->importRoots(); }, *BP->Plan);
  VPInstruction *BV = VPlanTransforms::runPass(
      "widenStores", [&](VPlan &) { return BP->widenStores(); }, *BP->Plan);
  if (!BV)
    return nullptr;
  // Import and widen the lanes of the BuildVectors level by level, the
  // BuildVectors of the operands of the recipes widened on one level forming
  // the next.
  SmallVector<VPInstruction *> BVs = {BV};
  while (!BVs.empty()) {
    VPlanTransforms::runPass(
        "importOperands",
        [&](VPlan &) {
          // Only the BuildVectors whose lanes are imported are widened.
          erase_if(BVs,
                   [&](VPInstruction *BV) { return !BP->importOperands(BV); });
        },
        *BP->Plan);
    BVs = VPlanTransforms::runPass(
        "widenOperands",
        [&](VPlan &) {
          SmallVector<VPInstruction *> OperandBVs;
          for (VPInstruction *BV : BVs)
            if (!BP->widenLoads(BV))
              append_range(OperandBVs, BP->widenBinOps(BV));
          // The BuildVectors of a level may share imported scalars, which are
          // un-imported only once all of them are tried.
          BP->unimportScalars();
          return OperandBVs;
        },
        *BP->Plan);
  }
  VPlanTransforms::runPass(
      "foldExtracts", [&](VPlan &) { BP->foldExtracts(); }, *BP->Plan);
  return BP;
}

InstructionCost BundlePlan::getCost() const {
  VPCostContext CostCtx(TTI, TLI, *Plan, CostKind);
  return Plan->getEntry()->cost(Plan->getSingleVF(), CostCtx) - ScalarCost;
}

unsigned BundlePlan::getNumRecipes() const { return Plan->getEntry()->size(); }

bool BundlePlan::canSinkRoots() {
  // canExecuteAt fails for the first root if more than MaxMemDepDistance
  // accesses lie between it and InsertPt; count them without alias queries.
  unsigned NumAccesses = 0;
  for (Instruction &I : make_range(std::next(getFirst(Roots)->getIterator()),
                                   InsertPt->getIterator()))
    if (I.mayReadOrWriteMemory() && ++NumAccesses > MaxMemDepDistance)
      return false;
  return all_of(Roots, [this](Value *Root) {
    return canExecuteAt(*cast<Instruction>(Root));
  });
}

bool BundlePlan::execute() {
  if (!canSinkRoots())
    return false;
  // Like legacy SLP, only fold constants.
  IRBuilder<TargetFolder> IRB(InsertPt->getIterator(),
                              TargetFolder(Plan->getDataLayout()));
  VPTransformState State(&TTI, Plan->getSingleVF(), /*LI=*/nullptr,
                         /*DT=*/nullptr, /*AC=*/nullptr, IRB, Plan.get(),
                         /*CurrentParentLoop=*/nullptr);
  Plan->execute(&State);
  return true;
}
