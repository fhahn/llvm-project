//===- VPRecipeBuilder.h - Helper class to build recipes --------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_TRANSFORMS_VECTORIZE_VPRECIPEBUILDER_H
#define LLVM_TRANSFORMS_VECTORIZE_VPRECIPEBUILDER_H

#include "LoopVectorizationPlanner.h"
#include "VPlan.h"
#include "llvm/Analysis/ScalarEvolutionExpressions.h"

namespace llvm {

class LoopVectorizationCostModel;
struct CompressedPtrInfo;

/// Helper class to create VPRecipies from IR instructions.
class VPRecipeBuilder {
  /// The VPlan new recipes are added to.
  VPlan &Plan;

  /// The profitablity analysis.
  LoopVectorizationCostModel &CM;

  VPBuilder Builder;

  /// Check if \p I can be widened at the first VF of Plan and possibly remove
  /// VFs from Plan such that the returned value holds for all its VFs. The
  /// function should not be called for memory instructions or calls.
  bool shouldWiden(Instruction *I) const;

  /// Check if \p VPI has an opcode that can be widened and return a
  /// widened recipe if it can. The function should only be called if the
  /// cost-model indicates that widening should be performed.
  VPRecipeWithIRFlags *tryToWiden(VPInstruction *VPI);

public:
  VPRecipeBuilder(VPlan &Plan, LoopVectorizationCostModel &CM)
      : Plan(Plan), CM(CM) {}

  /// Returns true if \p I needs to be predicated (i.e. cannot be executed
  /// unconditionally for all lanes) in the loop being vectorized.
  /// FIXME: Fully migrate logic to determine if mask is needed to VPlan.
  bool isPredicatedInst(Instruction *I) const;

  /// Returns true if the target prefers vectorized addressing.
  bool prefersVectorizedAddressing() const;

  /// Returns the interleave groups of the loop being vectorized.
  InterleavedAccessInfo &getInterleaveInfo() const;

  /// Returns true if a scalar epilogue may execute the last iterations.
  bool isEpilogueAllowed() const;

  /// Create and return a widened recipe for a non-phi recipe \p R if one can be
  /// created for the VFs of Plan, possibly removing VFs from Plan.
  VPRecipeBase *tryToCreateWidenNonPhiRecipe(VPSingleDefRecipe *R);

  /// Check if the load or store instruction \p VPI should widened for the
  /// first VF of Plan and potentially masked. Such instructions are handled by
  /// a recipe that takes an additional VPInstruction for the mask.
  VPRecipeBase *tryToWidenMemory(VPInstruction *VPI);

  /// Check if \p IG should be formed for the first VF of Plan and possibly
  /// remove VFs from Plan such that the returned value holds for all its VFs.
  bool shouldInterleave(const InterleaveGroup<Instruction> *IG);

  /// If \p VPI represents a histogram operation (as determined by
  /// LoopVectorizationLegality) make that safe for vectorization, by emitting a
  /// llvm.experimental.vector.histogram.add intrinsic in place of the Load +
  /// Add|Sub + Store operations that perform the histogram in the original
  /// scalar loop.
  VPHistogramRecipe *widenIfHistogram(VPInstruction *VPI);

  /// Returns the CompressedPtrInfo for \p VPI if it is a compressed load or
  /// store (as determined by LoopVectorizationLegality), otherwise
  /// std::nullopt.
  std::optional<CompressedPtrInfo> getCompressedPtrInfo(VPInstruction *VPI);

  /// Build a llvm.masked.expandload or llvm.masked.compressstore intrinsic for
  /// \p VPI. \p VPI must be a compressed memory operation.
  VPWidenMemIntrinsicRecipe *widenCompressedLoadOrStore(VPInstruction *VPI);

  /// If \p VPI is a store of a reduction into an invariant address, delete it.
  /// If it is the final store of a reduction result, a uniform store recipe
  /// will be created for it in the middle block. Returns `true` if replacement
  /// took place. The order of stores must be preserved, hence \p
  /// FinalRedStoresBuidler.
  bool replaceWithFinalIfReductionStore(VPInstruction *VPI,
                                        VPBuilder &FinalRedStoresBuilder);

  /// Build a replicating or single-scalar recipe for \p VPI. If it is
  /// predicated, add the mask as last operand. VFs may be removed from Plan to
  /// ensure same recipe behavior for all its VFs.
  VPSingleDefRecipe *handleReplication(VPInstruction *VPI);
};
} // end namespace llvm

#endif // LLVM_TRANSFORMS_VECTORIZE_VPRECIPEBUILDER_H
