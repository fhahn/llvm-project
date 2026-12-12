//===- VPlanTransforms.h - Utility VPlan to VPlan transforms --------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// This file provides utility VPlan to VPlan transformations.
//===----------------------------------------------------------------------===//

#ifndef LLVM_TRANSFORMS_VECTORIZE_VPLANTRANSFORMS_H
#define LLVM_TRANSFORMS_VECTORIZE_VPLANTRANSFORMS_H

#include "VPlan.h"
#include "VPlanVerifier.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/ScopeExit.h"
#include "llvm/Analysis/TargetTransformInfo.h"
#include "llvm/Support/Compiler.h"
#include <functional>
#include <tuple>
#include <type_traits>

namespace llvm {

class BranchProbabilityInfo;
class InductionDescriptor;
class Instruction;
class Loop;
class LoopVersioning;
class OptimizationRemarkEmitter;
class PHINode;
class ScalarEvolution;
class PredicatedScalarEvolution;
class RuntimePointerChecking;
class TargetLibraryInfo;
class TargetTransformInfo;

struct VPlanTransforms {
  /// Abort if -vplan-verify-each is set and \p Plan is invalid.
  LLVM_ABI_FOR_TEST static void verifyIfRequested(VPlan &Plan);

#ifndef NDEBUG
  LLVM_ABI_FOR_TEST static bool isPrintingRequested(const VPlan &Plan);

  /// Return \p PassName, suffixed with "@N" for the N-th run of a pass named
  /// \p PassName on a VPlan of \p Fn, for N > 1.
  LLVM_ABI_FOR_TEST static std::string getNumberedPassName(Function *Fn,
                                                           StringRef PassName);

  /// Print \p Plan of \p Fn before or after the pass \p NumberedPassName if
  /// requested.
  LLVM_ABI_FOR_TEST static void printIfRequested(VPlan &Plan, Function *Fn,
                                                 StringRef NumberedPassName,
                                                 bool After);
#endif

  /// Helper to run a VPlan pass \p Pass on \p VPlan, forwarding extra arguments
  /// to the pass. Performs verification/printing after each VPlan pass if
  /// requested via command line options.
  template <bool EnableVerify = true, typename PassTy, typename... ArgsTy>
  static decltype(auto) runPass(StringRef PassName, PassTy &&Pass, VPlan &Plan,
                                ArgsTy &&...Args) {
#ifndef NDEBUG
    Function *Fn = Plan.getScalarHeader()->getIRBasicBlock()->getParent();
    // Computing this is expensive, so only do it if any VPlan printing has
    // been requested.
    std::string NumberedPassName;
    if (isPrintingRequested(Plan))
      NumberedPassName = getNumberedPassName(Fn, PassName);

    printIfRequested(Plan, Fn, NumberedPassName, /*After=*/false);
#endif

    scope_exit PostTransformActions{[&]() {
#ifndef NDEBUG
      // Make sure to print before verification, so that output is more useful
      // in case of failures:
      printIfRequested(Plan, Fn, NumberedPassName, /*After=*/true);
#endif
      if (EnableVerify)
        verifyIfRequested(Plan);
    }};

    return std::forward<PassTy>(Pass)(Plan, std::forward<ArgsTy>(Args)...);
  }
#define RUN_VPLAN_PASS(PASS, ...)                                              \
  llvm::VPlanTransforms::runPass(#PASS, PASS, __VA_ARGS__)
#define RUN_VPLAN_PASS_NO_VERIFY(PASS, ...)                                    \
  llvm::VPlanTransforms::runPass<false>(#PASS, PASS, __VA_ARGS__)

  /// Create a base VPlan0, serving as the common starting point for all later
  /// candidates. It consists of an initial plain CFG loop with loop blocks from
  /// \p TheLoop being directly translated to VPBasicBlocks with VPInstruction
  /// corresponding to the input IR.
  ///
  /// The created loop is wrapped in an initial skeleton to facilitate
  /// vectorization, consisting of a vector pre-header, an exit block for the
  /// main vector loop (middle.block) and a new block as preheader of the scalar
  /// loop (scalar.ph). See below for an illustration. It also creates a
  /// VPValue expression for the original trip count.
  ///
  ///    [ ] <-- Plan's entry VPIRBasicBlock, wrapping the original loop's
  ///    / \       old preheader. Will contain iteration number check and SCEV
  ///   |   |      expansions.
  ///   |   |
  ///   /   v
  ///  |   [ ] <-- vector loop bypass (may consist of multiple blocks) will be
  ///  |  / |      added later.
  ///  | /  v
  ///  ||  [ ]     <-- vector pre header.
  ///  |/   |
  ///  |    v
  ///  |   [  ] \  <-- plain CFG loop wrapping original loop to be vectorized.
  ///  |   [  ]_|
  ///  |    |
  ///  |    v
  ///  |   [ ]   <--- middle-block with the branch to successors
  ///  |   / |
  ///  |  /  |
  ///  | |   v
  ///  \--->[ ]   <--- scalar preheader (initial a VPBasicBlock, which will be
  ///    |   |        replaced later by a VPIRBasicBlock wrapping the scalar
  ///    |   |         preheader basic block.
  ///    |   |
  ///        v      <-- edge from middle to exit iff epilogue is not required.
  ///    |  [ ] \
  ///    |  [ ]_|   <-- old scalar loop to handle remainder (scalar epilogue,
  ///    |   |          header wrapped in VPIRBasicBlock).
  ///    \   |
  ///     \  v
  ///      >[ ]     <-- original loop exit block(s), wrapped in VPIRBasicBlocks.
  LLVM_ABI_FOR_TEST static std::unique_ptr<VPlan>
  buildVPlan0(Loop *TheLoop, LoopInfo &LI, Type *InductionTy,
              PredicatedScalarEvolution &PSE, LoopVersioning *LVer = nullptr,
              function_ref<const BranchProbabilityInfo &()> GetBPI = nullptr);

  /// Add execution frequencies to each recipe in the loop body of \p Plan.
  /// Frequencies are computed from the branch weights in \p Plan.
  static void recordExecutionFrequencies(VPlan &Plan);

  /// Replace VPPhi recipes in \p Plan's header with corresponding
  /// VPHeaderPHIRecipe subclasses for inductions, reductions, and
  /// fixed-order recurrences. This processes all header phis and creates
  /// the appropriate widened recipe for each one. For fixed-order
  /// recurrences, also creates FirstOrderRecurrenceSplice instructions and
  /// sinks/hoists users as needed. Returns false if any fixed-order
  /// recurrence cannot be handled.
  LLVM_ABI_FOR_TEST static bool createHeaderPhiRecipes(
      VPlan &Plan, PredicatedScalarEvolution &PSE, Loop &OrigLoop,
      OptimizationRemarkEmitter *ORE, const VPDominatorTree &VPDT,
      const MapVector<PHINode *, InductionDescriptor> &Inductions,
      const MapVector<PHINode *, RecurrenceDescriptor> &Reductions,
      const MapVector<PHINode *, ConditionalInductionDescriptor>
          &ConditionalInductions,
      const SmallPtrSetImpl<const PHINode *> &FixedOrderRecurrences,
      const SmallPtrSetImpl<PHINode *> &InLoopReductions, bool AllowReordering);

  /// Finalize SCEV predicates by adding induction predicates from \p Plan to
  /// \p PSE and checking constraints. Returns false if predicated IVs have
  /// outside-loop uses via ExitingIVValue, if SCEV predicate complexity exceeds
  /// \p SCEVCheckThreshold, or if predicates are needed but \p OptForSize is
  /// true.
  static bool
  finalizeSCEVPredicates(VPlan &Plan, PredicatedScalarEvolution &PSE,
                         bool OptForSize, unsigned SCEVCheckThreshold,
                         OptimizationRemarkEmitter *ORE, Loop *TheLoop);

  /// Create VPReductionRecipes for in-loop reductions. This processes chains
  /// of operations contributing to in-loop reductions and creates appropriate
  /// VPReductionRecipe instances. Unordered in-loop reductions are left as is
  /// in VPlans with only the scalar VF.
  static void createInLoopReductionRecipes(VPlan &Plan);

  /// If a check is needed to guard executing the scalar epilogue loop, it will
  /// be added to the middle block. Must run after createLoopRegions and
  /// foldTailByMasking.
  LLVM_ABI_FOR_TEST static void addMiddleCheck(VPlan &Plan);

  // Create a check in \p CheckBlock to see if the vector loop should be
  // executed. May create VPExpandSCEV recipes in the plan's entry block.
  static void addMinimumIterationCheck(
      VPlan &Plan, ElementCount VF, unsigned UF,
      ElementCount MinProfitableTripCount, bool RequiresScalarEpilogue,
      bool TailFolded, Loop *OrigLoop, const uint32_t *MinItersBypassWeights,
      DebugLoc DL, PredicatedScalarEvolution &PSE, VPBasicBlock *CheckBlock);

  /// Add a new check block before the vector preheader to \p Plan to check if
  /// the main vector loop should be executed (TC >= VF * UF).
  static void
  addIterationCountCheckBlock(VPlan &Plan, ElementCount VF, unsigned UF,
                              bool RequiresScalarEpilogue, Loop *OrigLoop,
                              const uint32_t *MinItersBypassWeights,
                              DebugLoc DL, PredicatedScalarEvolution &PSE);

  /// Add a check to \p Plan to see if the epilogue vector loop should be
  /// executed.
  static void addMinimumVectorEpilogueIterationCheck(
      VPlan &Plan, VPValue *MainVectorTripCount, bool RequiresScalarEpilogue,
      ElementCount EpilogueVF, unsigned MainLoopStep, unsigned EpilogueLoopStep,
      ScalarEvolution &SE);

  /// Replace loops in \p Plan's flat CFG with VPRegionBlocks, turning \p Plan's
  /// flat CFG into a hierarchical CFG. For the outermost loop, also create the
  /// canonical IV's increment and adjust the latch terminator: replace
  /// BranchOnCond with BranchOnCount, using \p DL for the canonical IV.
  LLVM_ABI_FOR_TEST static void createLoopRegions(VPlan &Plan, DebugLoc DL);

  /// Connect \p CheckBlock to \p Plan, branching on \p Cond.
  static void attachVPCheckBlock(VPlan &Plan, VPValue *Cond,
                                 VPBasicBlock *CheckBlock,
                                 bool AddBranchWeights);
  static void attachCheckBlock(VPlan &Plan, Value *Cond, BasicBlock *CheckBlock,
                               bool AddBranchWeights);

  /// Generate the memory runtime checks of \p RtPtrChecking for \p TheLoop as
  /// recipes and attach the check block to \p Plan. \p VF and \p UF are used
  /// to compute the thresholds of difference checks.
  static void attachMemoryChecks(VPlan &Plan,
                                 const RuntimePointerChecking &RtPtrChecking,
                                 const Loop *TheLoop, ScalarEvolution &SE,
                                 ElementCount VF, unsigned UF,
                                 bool AddBranchWeights);

  /// Model the blocks the executed \p MainPlan generated for the main vector
  /// loop in \p EpiPlan during epilogue vectorization, wrapping each in a
  /// VPIRBasicBlock. Bypass edges are redirected to \p EpiPlan's scalar
  /// preheader, or its vector preheader for \p MainCheck, which only bypasses
  /// the main vector loop. The main vector loop's back-edge is not modeled.
  /// Returns the block wrapping \p MainPlan's scalar
  /// preheader, which becomes the epilogue iteration check.
  static VPIRBasicBlock *modelGeneratedMainLoopBlocks(VPlan &EpiPlan,
                                                      VPlan &MainPlan,
                                                      VPBasicBlock *MainCheck);

  /// Replaces the VPInstructions in \p Plan with corresponding
  /// widen recipes. Returns false if any VPInstructions could not be converted
  /// to a wide recipe if needed. Uses \p PSE to detect contiguous memory
  /// accesses w.r.t. the \p OuterLoop induction variable.
  LLVM_ABI_FOR_TEST static bool tryToConvertVPInstructionsToVPRecipes(
      VPlan &Plan, const TargetLibraryInfo &TLI, PredicatedScalarEvolution &PSE,
      Loop *OuterLoop);

  /// Try to legalize reductions with multiple in-loop uses. Currently only
  /// strict and non-strict min/max reductions used by FindLastIV reductions are
  /// supported, corresponding to computing the first and last argmin/argmax,
  /// respectively. Otherwise return false.
  static bool handleMultiUseReductions(VPlan &Plan,
                                       OptimizationRemarkEmitter *ORE,
                                       Loop *TheLoop);

  /// Check if \p Plan contains any FMaxNum or FMinNum reductions. If they do,
  /// try to update the vector loop to exit early if any input is NaN and resume
  /// executing in the scalar loop to handle the NaNs there. Return false if
  /// this attempt was unsuccessful.
  static bool handleMaxMinNumReductions(VPlan &Plan);

  /// Check if \p Plan contains any FindLast reductions. If it does, try to
  /// update the vector loop to save the appropriate state using selects
  /// for entire vectors for both the latest mask containing at least one active
  /// element and the corresponding data vector. Return false if this attempt
  /// was unsuccessful.
  static bool handleFindLastReductions(VPlan &Plan);

  /// Widens compressing memory loads/stores. Loads/stores where the pointer is
  /// derived from a conditional induction PHI are replaced with expandloads or
  /// compressstores respectively. The backedge value of the conditional
  /// induction PHI is updated to increment by the number of active lanes of
  /// the block mask.
  /// Returns false if any memory operation could not be updated (e.g., due to
  /// having a mask that does not match the PHI). Uses \p CM for legality.
  static bool widenCompressingPatterns(VPlan &Plan,
                                       LoopVectorizationCostModel &CM,
                                       ScalarEvolution &SE);

  /// Clear NSW/NUW flags from reduction instructions if necessary.
  static void clearReductionWrapFlags(VPlan &Plan);

  /// Explicitly unroll \p Plan by \p UF.
  static void unrollByUF(VPlan &Plan, unsigned UF);

  /// Replace replicating VPReplicateRecipe, VPScalarIVStepsRecipe and
  /// VPInstruction in \p Plan with \p VF single-scalar recipes, packed into
  /// BuildVectors for vector users. Replicate regions are dissolved by
  /// replicating their blocks and their recipes \p VF times.
  /// TODO: Also dissolve replicate regions with live outs.
  static void replicateByVF(VPlan &Plan, ElementCount VF);

  /// Optimize \p Plan based on \p BestVF and \p BestUF. This may restrict the
  /// resulting plan to \p BestVF and \p BestUF.
  static void optimizeForVFAndUF(VPlan &Plan, ElementCount BestVF,
                                 unsigned BestUF,
                                 PredicatedScalarEvolution &PSE);

  /// Try to simplify VPInstruction::ExplicitVectorLength recipes when the AVL
  /// is known to be <= VF, replacing them with the AVL directly.
  static bool simplifyKnownEVL(VPlan &Plan, ElementCount VF,
                               PredicatedScalarEvolution &PSE);

  /// Apply VPlan-to-VPlan optimizations to \p Plan, including induction recipe
  /// optimizations, dead recipe removal, replicate region optimizations and
  /// block merging.
  LLVM_ABI_FOR_TEST static void optimize(VPlan &Plan);

  /// Remove redundant VPBasicBlocks by merging them into their single
  /// predecessor if the latter has a single successor.
  static bool mergeBlocksIntoPredecessors(VPlan &Plan);

  /// Wrap predicated VPReplicateRecipes with a mask operand in an if-then
  /// region block and remove the mask operand. Optimize the created regions by
  /// iteratively sinking scalar operands into the region, followed by merging
  /// regions until no improvements are remaining.
  static void createAndOptimizeReplicateRegions(VPlan &Plan);

  /// Materialize the abstract header mask of the loop region into concrete
  /// recipes: an active-lane-mask if \p UseActiveLaneMask (with a PHI if \p
  /// UseActiveLaneMaskForControlFlow), else (WideCanonicalIV icmp ule BTC).
  /// LastActiveLane(HeaderMask) is replaced by BTC - CanonicalIV.
  static void
  materializeHeaderMaskAndLastActiveLane(VPlan &Plan, bool UseActiveLaneMask,
                                         bool UseActiveLaneMaskForControlFlow);

  /// Insert truncates and extends for any truncated recipe. Redundant casts
  /// will be folded later.
  static void
  truncateToMinimalBitwidths(VPlan &Plan,
                             const MapVector<Instruction *, uint64_t> &MinBWs);

  /// Check \p Plan's live-ins and replace them with constants, if they can be
  /// simplified via SCEV.
  static void simplifyLiveInsWithSCEV(VPlan &Plan,
                                      PredicatedScalarEvolution &PSE);

  /// Replace symbolic strides from \p StridesMap in \p Plan with constants when
  /// possible.
  static void replaceSymbolicStrides(VPlan &Plan,
                                     PredicatedScalarEvolution &PSE,
                                     const SymbolicStrideMap &StridesMap,
                                     const VPDominatorTree &VPDT);

  /// Drop poison flags from recipes that may generate a poison value that is
  /// used after vectorization, even when their operands are not poison. Those
  /// recipes meet the following conditions:
  ///  * Contribute to the address computation of a recipe generating a widen
  ///    memory load/store (VPWidenMemoryInstructionRecipe or
  ///    VPInterleaveRecipe).
  ///  * Such a widen memory load/store is masked, but not with the header mask.
  static void dropPoisonGeneratingRecipes(VPlan &Plan);

  /// Add a VPCurrentIterationPHIRecipe and related recipes to \p Plan and
  /// replaces all uses of the canonical IV except for the canonical IV
  /// increment with a VPCurrentIterationPHIRecipe. The canonical IV is only
  /// used to control the loop after this transformation.
  static void
  addExplicitVectorLength(VPlan &Plan,
                          const std::optional<unsigned> &MaxEVLSafeElements);

  /// Optimize recipes which use an EVL-based header mask to VP intrinsics, for
  /// example:
  ///
  /// %mask = icmp ult step-vector, EVL
  /// %load = load %ptr, %mask
  /// -->
  /// %load = vp.load %ptr, EVL
  static void optimizeEVLMasks(VPlan &Plan);

  /// For each interleave group which \p CM decided to interleave, replace the
  /// recipes widening its memory instructions with a single VPInterleaveRecipe
  /// at its insertion point. Removes VFs from \p Plan so the decisions are the
  /// same for all its VFs. If \p CreateNarrowablePlans is set, also return
  /// copies of \p Plan, each restricted to one of its VFs, with the groups
  /// formed that are not interleaved, whose members are all unmasked
  /// gathers/scatters and that narrowInterleaveGroups can narrow at that VF.
  static SmallVector<std::unique_ptr<VPlan>>
  createInterleaveGroups(VPlan &Plan, LoopVectorizationCostModel &CM,
                         bool CreateNarrowablePlans,
                         const TargetTransformInfo &TTI);

  /// Transform widen memory recipes into strided access recipes when legal
  /// and profitable. Removes VFs from \p Plan to maintain consistency with
  /// its widen decisions, and uses \p CM to evaluate the cost.
  static void convertToStridedAccesses(VPlan &Plan,
                                       PredicatedScalarEvolution &PSE, Loop &L,
                                       LoopVectorizationCostModel &CM);

  /// Expand mask.beforefirst into an active-lane-mask of its first active lane
  /// for the VFs of \p Plan where it is expensive, removing VFs from \p Plan
  /// so the decision is the same for all of its VFs. The cost is computed using
  /// \p CM.
  static void expandMaskBeforeFirst(VPlan &Plan,
                                    LoopVectorizationCostModel &CM);

  /// Remove dead recipes from \p Plan.
  static void removeDeadRecipes(VPlan &Plan);

  /// Check if all loads in the loop are dereferenceable. Iterates over the
  /// loop body blocks reachable from \p HeaderVPBB. Returns false if any
  /// non-dereferenceable load is found.
  static bool areAllLoadsDereferenceable(VPBasicBlock *HeaderVPBB,
                                         Loop *TheLoop,
                                         PredicatedScalarEvolution &PSE,
                                         DominatorTree &DT,
                                         AssumptionCache *AC);

  /// If a single exit has multiple conditions combined together, split them
  /// and create new exiting blocks. Currently limited to a single exit in the
  /// latch block.
  static bool splitCombinedExits(VPlan &Plan, PredicatedScalarEvolution &PSE,
                                 Loop *TheLoop);

  /// Update \p Plan to account for uncountable early exits by introducing
  /// appropriate branching logic in the latch that handles early exits and the
  /// latch exit condition. Without stores, multiple uncountable exits are
  /// handled with a dispatch block that determines which exit to take based on
  /// lane-by-lane semantics. With stores, only a single uncountable exit is
  /// supported: all memory ops except the load feeding the uncountable exit
  /// condition are masked to the lanes before the first exiting lane, and the
  /// scalar loop resumes at that lane.
  LLVM_ABI_FOR_TEST static bool
  handleUncountableExits(VPlan &Plan, OptimizationRemarkEmitter *ORE,
                         Loop *TheLoop, PredicatedScalarEvolution &PSE,
                         DominatorTree &DT, AssumptionCache *AC);

  /// Disconnect countable early exits from the loop.
  LLVM_ABI_FOR_TEST static void handleCountableEarlyExits(VPlan &Plan);

  /// Replaces the exit condition from
  ///   (branch-on-cond eq CanonicalIVInc, VectorTripCount)
  /// to
  ///   (branch-on-cond eq AVLNext, 0)
  static void convertEVLExitCond(VPlan &Plan);

  /// Replace loop regions with explicit CFG.
  static void dissolveLoopRegions(VPlan &Plan);

  /// Expand BranchOnTwoConds instructions into explicit CFG with
  /// BranchOnCond instructions. Should be called after dissolveLoopRegions.
  static void expandBranchOnTwoConds(VPlan &Plan);

  /// Transform loops with variable-length stepping after region
  /// dissolution.
  ///
  /// Once loop regions are replaced with explicit CFG, loops can step with
  /// variable vector lengths instead of fixed lengths. This transformation:
  ///  * Makes CurrentIteration-Phi concrete.
  //   * Removes CanonicalIV and increment.
  static void convertToVariableLengthStep(VPlan &Plan);

  /// Lower abstract recipes to concrete ones, that can be codegen'd.
  static void convertToConcreteRecipes(VPlan &Plan);

  /// This function converts initial recipes to the abstract recipes and
  /// removes VFs from \p Plan based on cost model for following optimizations
  /// and cost estimations. The converted abstract recipes will lower to
  /// concrete recipes before codegen. The cost is computed using \p CM.
  static void convertToAbstractRecipes(VPlan &Plan,
                                       LoopVectorizationCostModel &CM);

  /// Perform instcombine-like simplifications on recipes in \p Plan.
  static void combineRecipes(VPlan &Plan);

  /// Cancel out redundant reverses in \p Plan, e.g. reverse(reverse(x)) -> x.
  static void simplifyReverses(VPlan &Plan);

  /// Remove BranchOnCond recipes with true or false conditions together with
  /// removing dead edges to their successors. If \p OnlyLatches is true, only
  /// process loop latches. Returns true if incoming values from any phi-like
  /// recipe have been removed.
  LLVM_ABI_FOR_TEST static bool removeBranchOnConst(VPlan &Plan,
                                                    bool OnlyLatches = false);

  /// Perform common-subexpression-elimination on \p Plan.
  static void cse(VPlan &Plan, const VPDominatorTree &VPDT);

  /// If there's a single exit block, optimize its phi recipes that use exiting
  /// IV values by feeding them precomputed end values instead, possibly taken
  /// one step backwards.
  static void optimizeInductionLiveOutUsers(VPlan &Plan,
                                            PredicatedScalarEvolution &PSE,
                                            const Loop *L);

  /// Add explicit broadcasts for live-ins and VPValues defined in \p Plan's entry block if they are used as vectors.
  static void materializeBroadcasts(VPlan &Plan);

  /// Hoist predicated loads from the same address to the loop entry block, if
  /// they are guaranteed to execute on both paths (i.e., in replicate regions
  /// with complementary masks P and NOT P).
  static void hoistPredicatedLoads(VPlan &Plan, PredicatedScalarEvolution &PSE,
                                   const Loop *L);

  /// Sink predicated stores to the same address with complementary predicates
  /// (P and NOT P) to an unconditional store with select recipes for the
  /// stored values. This eliminates branching overhead when all paths
  /// unconditionally store to the same location.
  static void sinkPredicatedStores(VPlan &Plan, PredicatedScalarEvolution &PSE,
                                   const Loop *L);

  /// Widens memory operations by a factor of UF based on a target hook.
  /// This allows targets to use wider memory operations when profitable.
  static void widenMemoryAccessesByUF(VPlan &Plan, ElementCount VF, unsigned UF,
                                      const TargetTransformInfo &TTI);

  // Materialize vector trip counts for constants early if it can simply be
  // computed as (Original TC / VF * UF) * VF * UF.
  static void
  materializeConstantVectorTripCount(VPlan &Plan, ElementCount BestVF,
                                     unsigned BestUF,
                                     PredicatedScalarEvolution &PSE);

  /// Materialize vector trip count computations to a set of VPInstructions.
  /// \p Step is used as the step value for the trip count computation.
  /// \p MaxRuntimeStep is the maximum possible runtime value of Step, used to
  /// prove the trip count is divisible by the step for scalable VFs.
  static void materializeVectorTripCount(
      VPlan &Plan, VPBasicBlock *VectorPHVPBB, bool TailByMasking,
      bool RequiresScalarEpilogue, VPValue *Step,
      std::optional<uint64_t> MaxRuntimeStep = std::nullopt);

  /// Add explicit Unpack recipes to extract scalars from vectors as needed.
  static void materializeUnpacks(VPlan &Plan);

  /// Materialize UF, VF and VFxUF to be computed explicitly using
  /// VPInstructions.
  static void materializeFactors(VPlan &Plan, VPBasicBlock *VectorPH,
                                 ElementCount VF);

  /// Attaches the alias-mask to the existing header-mask.
  static void attachAliasMaskToHeaderMask(VPlan &Plan);

  /// Materializes the alias mask within \p AliasCheckVPBB, which must be
  /// dominated by the SCEV checks, as the pointer bounds of \p DiffChecks are
  /// only valid if the SCEV predicates hold. Updates the header mask of the
  /// loop to use the alias mask. Returns the clamped VF.
  static VPValue *materializeAliasMask(VPlan &Plan,
                                       VPBasicBlock *AliasCheckVPBB,
                                       ArrayRef<PointerDiffInfo> DiffChecks,
                                       ScalarEvolution &SE);

  /// Materializes the alias mask within a check block before the loop. The
  /// vector loop will only be entered if the clamped VF from the alias mask
  /// is not scalar.
  static void
  materializeAliasMaskCheckBlock(VPlan &Plan,
                                 ArrayRef<PointerDiffInfo> DiffChecks,
                                 ScalarEvolution &SE, bool HasBranchWeights);

  /// Expand VPExpandSCEVRecipes in \p Plan's entry block to VPInstructions.
  /// Recipes wrapping a SCEVAddRecExpr are kept for later IR-level expansion.
  static void expandSCEVsToVPInstructions(VPlan &Plan, ScalarEvolution &SE);

  /// Expand remaining VPExpandSCEVRecipes in \p Plan's entry block using
  /// SCEVExpander. Each VPExpandSCEVRecipe is replaced with a live-in wrapping
  /// the expanded IR value. A mapping from SCEV expressions to their expanded
  /// IR value is returned.
  static DenseMap<const SCEV *, Value *> expandSCEVs(VPlan &Plan,
                                                     ScalarEvolution &SE);

  /// Try to find a single VF among \p Plan's VFs for which all interleave
  /// groups (with known minimum VF elements) can be replaced by wide loads and
  /// stores processing VF elements, if all transformed interleave groups access
  /// the full vector width (checked via the maximum vector register width). If
  /// the transformation can be applied, the original \p Plan will be split in
  /// 2:
  ///  1. The original Plan with the single VF containing the optimized recipes
  ///  using wide loads instead of interleave groups.
  ///  2. A new clone which contains all VFs of Plan except the optimized VF.
  ///
  /// This effectively is a very simple form of loop-aware SLP, where we use
  /// interleave groups to identify candidates.
  static std::unique_ptr<VPlan>
  narrowInterleaveGroups(VPlan &Plan, const TargetTransformInfo &TTI);

  /// Adapts the vector loop region for tail folding by introducing a header
  /// mask and conditionally executing the content of the region:
  ///
  /// Vector loop region before:
  /// +-------------------------------------------+
  /// |%iv = ...                                  |
  /// |...                                        |
  /// |%iv.next = add %iv, vfxuf                  |
  /// |branch-on-count %iv.next, vector-trip-count|
  /// +-------------------------------------------+
  ///
  /// Vector loop region after:
  /// +-------------------------------------------+
  /// |%iv = ...                                  |
  /// |%wide.iv = widen-canonical-iv ...          |
  /// |%header-mask = icmp ule %wide.iv, BTC      |
  /// |branch-on-cond %header-mask                |---+
  /// +-------------------------------------------+   |
  ///                      |                          |
  ///                      v                          |
  /// +-------------------------------------------+   |
  /// |                   ...                     |   |
  /// +-------------------------------------------+   |
  ///                      |                          |
  ///                      v                          |
  /// +-------------------------------------------+   |
  /// |<phis> = phi [..., ...], [poison, header]  |
  /// |%iv.next = add %iv, vfxuf                  |<--+
  /// |branch-on-count %iv.next, vector-trip-count|
  /// +-------------------------------------------+
  ///
  /// Any VPInstruction::ExtractLastLanes are also updated to extract from the
  /// last active lane of the header mask.
  static void foldTailByMasking(VPlan &Plan);

  /// Predicate and linearize the control-flow in the only loop region of
  /// \p Plan.
  static void introduceMasksAndLinearize(VPlan &Plan);

  /// Replace a VPWidenCanonicalIVRecipe if it is present in \p Plan, with a
  /// VPWidenIntOrFpInductionRecipe, provided it would not cause additional
  /// spills for \p VF at unroll factor \p UF.
  static void
  replaceWideCanonicalIVWithWideIV(VPlan &Plan, ScalarEvolution &SE,
                                   const TargetTransformInfo &TTI,
                                   TargetTransformInfo::TargetCostKind CostKind,
                                   ElementCount VF, unsigned UF);

  /// Add branch weight metadata, if the \p Plan's middle block is terminated by
  /// a BranchOnCond recipe.
  static void
  addBranchWeightToMiddleTerminator(VPlan &Plan, ElementCount VF,
                                    std::optional<unsigned> VScaleForTuning);

  /// Adjust first-order recurrence users in the middle block: create
  /// penultimate element extracts for LCSSA phi users, and handle penultimate
  /// extracts of the last active lane edge.
  static void adjustFirstOrderRecurrenceMiddleUsers(VPlan &Plan);

  /// Optimize FindLast reductions selecting IVs (or expressions of IVs) by
  /// converting them to FindIV reductions, if their IV range excludes a
  /// suitable sentinel value. For expressions of IVs, the expression is sunk
  /// to the middle block. The decision is based on SCEV expressions for \p L,
  /// so this must run before any transform that changes the plan's iteration
  /// space relative to \p L.
  static void optimizeFindIVReductions(VPlan &Plan,
                                       PredicatedScalarEvolution &PSE, Loop &L);

  /// Detect and create partial reduction recipes for scaled or unordered
  /// reductions in \p Plan. Must be called after recipe construction. If
  /// partial reductions are only valid for a subset of the VFs of \p Plan, the
  /// other VFs are removed. The cost is computed using \p CM.
  static void createPartialReductions(VPlan &Plan,
                                      LoopVectorizationCostModel &CM);

  /// Convert load/store VPInstructions in \p Plan into widened or replicate
  /// recipes, based on the decisions of \p CM. Non load/store input
  /// instructions are left unchanged.
  static void makeMemOpWideningDecisions(VPlan &Plan,
                                         LoopVectorizationCostModel &CM);

  /// Make VPlan-based scalarization decision prior to delegating to the ones
  /// made by the legacy CM. Only transforms "usesFirstLaneOnly` def-use chains
  /// enabled by prior widening of consecutive memory operations, interleave
  /// groups and calls for now.
  static void makeScalarizationDecisions(VPlan &Plan);

  /// Convert call VPInstructions in \p Plan into widened call, vector
  /// intrinsic or replicate recipes based on a cost comparison via \p CM.
  /// If any call was widened, make scalarization decisions again, as widened
  /// calls may only use the first lane of some operands.
  static void makeCallWideningDecisions(VPlan &Plan,
                                        LoopVectorizationCostModel &CM);

  /// Replace truncates of a wide induction, or of that induction's increment,
  /// by a VPWidenIntOrFpInductionRecipe producing the truncated type directly.
  /// The canonical induction is narrowed even when the target reports the
  /// truncate as free. If narrowing is only profitable for a subset of the VFs
  /// of \p Plan, the other VFs are removed.
  static void narrowInductionTruncates(VPlan &Plan,
                                       const TargetTransformInfo &TTI);

  /// Wrap reduction operations and their vp.merge in expression recipes when
  /// the merge is expected to be folded, to better model the cost and register
  /// pressure of the \p Plan. The cost of \p Plan is computed using \p CM.
  static void foldPredicateMerge(VPlan &Plan, LoopVectorizationCostModel &CM);
};

/// A sequence of VPlan passes. run() takes each VPlan through all passes in
/// order. VPlans returned by a pass are queued and run the passes after it.
/// A VPlan for which a pass added via ADD_VPLAN_PASS_OR_DROP returns false is
/// dropped.
class VPlanPassManager {
  /// Runs a pass on a VPlan, adding the VPlans it created to the vector.
  /// Returns false if the VPlan is dropped.
  using PassFn =
      std::function<bool(VPlan &, SmallVectorImpl<std::unique_ptr<VPlan>> &)>;

  SmallVector<PassFn> Passes;

public:
  /// Add \p Pass named \p PassName to \p PM, to be run via
  /// VPlanTransforms::runPass with \p Args. \p Pass returns void, bool, or a
  /// VPlan or a vector of VPlans it created. A bool result is ignored, unless
  /// \p DropOnFalse is set: then \p Pass must return bool, and false drops the
  /// VPlan. Arguments passed as lvalues are bound by reference and must outlive
  /// run(); other arguments are stored by value.
  template <bool DropOnFalse = false, typename PassTy, typename... ArgsTy>
  static void addPass(StringRef PassName, PassTy &&Pass, VPlanPassManager &PM,
                      ArgsTy &&...Args) {
    PM.Passes.push_back(
        [PassName, Pass = std::forward<PassTy>(Pass),
         BoundArgs = std::tuple<ArgsTy...>(std::forward<ArgsTy>(Args)...)](
            VPlan &Plan, SmallVectorImpl<std::unique_ptr<VPlan>> &NewPlans) {
          auto RunPass = [&](auto &...PassArgs) {
            return VPlanTransforms::runPass(PassName, Pass, Plan, PassArgs...);
          };
          using RetTy = decltype(std::apply(RunPass, BoundArgs));
          if constexpr (DropOnFalse) {
            static_assert(std::is_same_v<RetTy, bool>,
                          "Only passes returning bool can drop VPlans");
            return std::apply(RunPass, BoundArgs);
          } else if constexpr (std::is_void_v<RetTy> ||
                               std::is_same_v<RetTy, bool>) {
            std::apply(RunPass, BoundArgs);
          } else if constexpr (std::is_same_v<RetTy, std::unique_ptr<VPlan>>) {
            if (std::unique_ptr<VPlan> NewPlan = std::apply(RunPass, BoundArgs))
              NewPlans.push_back(std::move(NewPlan));
          } else {
            static_assert(
                std::is_same_v<RetTy, SmallVector<std::unique_ptr<VPlan>>>,
                "Passes added to a VPlanPassManager must return void, bool, a "
                "VPlan or a vector of VPlans");
            for (std::unique_ptr<VPlan> &NewPlan :
                 std::apply(RunPass, BoundArgs))
              NewPlans.push_back(std::move(NewPlan));
          }
          return true;
        });
  }

  /// Run all passes on \p Plan and the VPlans created from it; append the ones
  /// not dropped to \p Out, each after the VPlan it was created from. Returns
  /// the dropped VPlans.
  SmallVector<std::unique_ptr<VPlan>>
  run(std::unique_ptr<VPlan> Plan,
      SmallVectorImpl<std::unique_ptr<VPlan>> &Out) const {
    SmallVector<std::unique_ptr<VPlan>> Dropped;
    // VPlans to run, with the index of the first pass to run on them.
    SmallVector<std::pair<std::unique_ptr<VPlan>, unsigned>> Worklist;
    Worklist.emplace_back(std::move(Plan), 0);
    for (unsigned I = 0; I != Worklist.size(); ++I) {
      auto [P, Start] = std::move(Worklist[I]);
      bool Keep = true;
      for (unsigned Idx = Start; Keep && Idx != Passes.size(); ++Idx) {
        SmallVector<std::unique_ptr<VPlan>> NewPlans;
        Keep = Passes[Idx](*P, NewPlans);
        for (std::unique_ptr<VPlan> &NewPlan : NewPlans)
          Worklist.emplace_back(std::move(NewPlan), Idx + 1);
      }
      assert((!Keep || verifyVPlanIsValid(*P)) && "VPlan is invalid");
      (Keep ? Out : Dropped).push_back(std::move(P));
    }
    return Dropped;
  }
};

/// Add PASS to a VPlanPassManager, the counterpart of RUN_VPLAN_PASS: the
/// VPlanPassManager takes the place of the VPlan, followed by the arguments of
/// the pass.
#define ADD_VPLAN_PASS(PASS, ...)                                              \
  llvm::VPlanPassManager::addPass(#PASS, PASS, __VA_ARGS__)
/// Like ADD_VPLAN_PASS, for a pass returning bool: the VPlan is dropped if it
/// returns false.
#define ADD_VPLAN_PASS_OR_DROP(PASS, ...)                                      \
  llvm::VPlanPassManager::addPass</*DropOnFalse=*/true>(#PASS, PASS,           \
                                                        __VA_ARGS__)

} // namespace llvm

#endif // LLVM_TRANSFORMS_VECTORIZE_VPLANTRANSFORMS_H
