//===- SLPVPlan.h - SLP vectorization of bundles via VPlan ------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Internal header used by SLPVectorizer.cpp. It declares the VPlan-based SLP
// path, which vectorizes a bundle of root scalars with a VPlan instead of an
// SLP tree.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TRANSFORMS_VECTORIZE_SLPVECTORIZER_SLPVPLAN_H
#define LLVM_LIB_TRANSFORMS_VECTORIZE_SLPVECTORIZER_SLPVPLAN_H

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/TargetTransformInfo.h"
#include "llvm/Support/InstructionCost.h"
#include <memory>

namespace llvm {
class Function;
class Instruction;
class ScalarEvolution;
class TargetLibraryInfo;
class Value;
class VPInstruction;
class VPlan;
class VPSingleDefRecipe;
} // namespace llvm

namespace llvm::slpvectorizer {

/// The VPlan of a bundle of root scalars of a block, one per lane. The roots
/// are imported into the plan as scalar VPInstructions, whose scalars are then
/// widened as far as legal. The plan is costed against the scalars it replaces
/// and executed before the last root, if the roots can move there.
class BundlePlan {
  const TargetTransformInfo &TTI;
  const TargetLibraryInfo &TLI;
  ScalarEvolution &SE;
  /// The IR is not changed before the plan is executed, so one batch serves
  /// all alias queries of the plan.
  BatchAAResults BatchAA;
  TTI::TargetCostKind CostKind;

  std::unique_ptr<VPlan> Plan;

  /// The roots, in lane order.
  SmallVector<Value *> Roots;

  /// The instruction to execute the plan before, the last root in its block.
  Instruction *InsertPt;

  /// The cost at VF 1 of the scalars replaced by widened recipes.
  InstructionCost ScalarCost = 0;

  /// The IR instructions whose scalars are replaced by widened recipes, in the
  /// order they are replaced. Inline for the roots and one level of operands
  /// of bundles of at most 4 lanes.
  SmallSetVector<Instruction *, 8> Replaced;

  BundlePlan(Function &F, ArrayRef<Value *> Roots,
             const TargetTransformInfo &TTI, const TargetLibraryInfo &TLI,
             ScalarEvolution &SE, AAResults &AA);

  /// Returns true if \p I can execute at InsertPt: if it accesses memory,
  /// every instruction between them transfers execution to its successor if
  /// \p I writes memory, and neither writes memory \p I accesses nor reads
  /// memory \p I writes, assuming a conflict beyond MaxMemDepDistance
  /// instructions that may conflict. If \p I only reads memory, the roots are
  /// skipped: they execute after it, and canSinkRoots checks each root against
  /// the instructions after it. \p I must transfer execution to its successor.
  bool canExecuteAt(Instruction &I);

  /// Returns true if the roots can execute at the last root. The alias queries
  /// of this check are the most expensive part of the plan, so only execute
  /// runs it.
  bool canSinkRoots();

  /// Imports the roots into the plan.
  void importRoots();

  /// Replaces the scalar stores of the plan by a widened store of a
  /// BuildVector of the stored values, if their addresses are consecutive in
  /// lane order, and returns the BuildVector, or nullptr.
  VPInstruction *widenStores();

  /// Returns true if \p I, an operand of imported scalars, may be imported: a
  /// binary operator or a simple load that can execute at InsertPt, of the
  /// block of the roots, all of whose users are replaced by widened recipes.
  /// An instruction of the plan that is not widened stays in the IR, using its
  /// operands.
  bool canImport(Instruction &I);

  /// Imports the lanes of \p BV, if all of them may be imported: each widening
  /// replaces all lanes of a BuildVector. Returns true if they are imported.
  bool importOperands(VPInstruction *BV);

  /// Replaces the imported scalars that are not widened by the live-ins of
  /// their IR values and erases them, leaving the BuildVectors using them as
  /// gathers.
  void unimportScalars();

  /// Replaces \p BV by a consecutive widened load, if its lanes are scalar
  /// loads of consecutive addresses in lane order, and returns true if it does.
  bool widenLoads(VPInstruction *BV);

  /// Replaces \p BV by a widened binary operator of BuildVectors of the
  /// operands of its lanes, if they are distinct scalar binary operators of the
  /// same opcode, and returns these BuildVectors, or none.
  SmallVector<VPInstruction *> widenBinOps(VPInstruction *BV);

  /// Replaces the remaining uses of each of \p Scalars, imported scalars
  /// replaced by \p Widened, by an extract of its lane of \p Widened.
  void extractRemainingUses(ArrayRef<VPInstruction *> Scalars,
                            VPSingleDefRecipe *Widened);

  /// Replaces each BuildVector of the plan by the vector its lanes are
  /// extracted from, if they are the extracts of all lanes of one vector in
  /// lane order.
  void foldExtracts();

  /// Erases \p Scalars, replaced by widened recipes, and accounts for their
  /// cost.
  void eraseReplacedScalars(ArrayRef<VPInstruction *> Scalars);

public:
  ~BundlePlan();

  /// Returns the plan of \p Roots, instructions of one block in lane order, or
  /// nullptr if they cannot be widened. Whether the roots can move to the last
  /// root is checked only by execute.
  static std::unique_ptr<BundlePlan> create(ArrayRef<Value *> Roots,
                                            const TargetTransformInfo &TTI,
                                            const TargetLibraryInfo &TLI,
                                            ScalarEvolution &SE, AAResults &AA);

  /// Returns the cost of the plan minus the cost of the scalars it replaces.
  InstructionCost getCost() const;

  /// Returns the number of recipes of the plan.
  unsigned getNumRecipes() const;

  /// Returns the IR instructions the plan replaces.
  ArrayRef<Instruction *> getReplaced() const { return Replaced.getArrayRef(); }

  /// Executes the plan before the last root and returns true, if the roots can
  /// move to it; otherwise returns false, leaving the IR unchanged. The caller
  /// erases the replaced instructions.
  bool execute();
};

} // namespace llvm::slpvectorizer

#endif // LLVM_LIB_TRANSFORMS_VECTORIZE_SLPVECTORIZER_SLPVPLAN_H
