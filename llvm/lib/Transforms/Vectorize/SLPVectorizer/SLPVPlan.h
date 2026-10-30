//===- SLPVPlan.h - SLP vectorization of stores via VPlan -------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Internal header used by SLPVectorizer.cpp. It declares the VPlan-based SLP
// path, which builds, costs and executes a VPlan for the bundles of
// consecutive stores it supports, instead of the SLP tree.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_LIB_TRANSFORMS_VECTORIZE_SLPVECTORIZER_SLPVPLAN_H
#define LLVM_LIB_TRANSFORMS_VECTORIZE_SLPVECTORIZER_SLPVPLAN_H

#include "llvm/ADT/ArrayRef.h"

namespace llvm {
class Instruction;
class LoopInfo;
class OptimizationRemarkEmitter;
class ScalarEvolution;
class TargetLibraryInfo;
class TargetTransformInfo;
class Value;
struct VectorizeOptions;
} // namespace llvm

namespace llvm::slpvectorizer {

/// Returns the instruction before which a VPlan vectorizes \p Chain, stores
/// sorted by address, instead of the SLP tree, or nullptr if VPlan does not
/// support \p Chain.
Instruction *getVPlanInsertPoint(ArrayRef<Value *> Chain,
                                 const TargetTransformInfo &TTI,
                                 ScalarEvolution &SE, const LoopInfo &LI);

/// Vectorizes \p Chain before \p InsertPt with a VPlan, if profitable.
/// Returns whether it was vectorized, setting \p TreeSize like legacy SLP. The
/// caller erases the vectorized stores.
bool vectorizeStoreChainWithVPlan(ArrayRef<Value *> Chain,
                                  Instruction *InsertPt,
                                  const VectorizeOptions &Opts,
                                  const TargetTransformInfo &TTI,
                                  const TargetLibraryInfo &TLI,
                                  OptimizationRemarkEmitter &ORE,
                                  unsigned &TreeSize);

} // namespace llvm::slpvectorizer

#endif // LLVM_LIB_TRANSFORMS_VECTORIZE_SLPVECTORIZER_SLPVPLAN_H
