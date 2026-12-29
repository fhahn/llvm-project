//===- InstCombine.h - InstCombine pass -------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
///
/// This file provides the primary interface to the instcombine pass. This pass
/// is suitable for use in the new pass manager. For a pass that works with the
/// legacy pass manager, use \c createInstructionCombiningPass().
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_TRANSFORMS_INSTCOMBINE_INSTCOMBINE_H
#define LLVM_TRANSFORMS_INSTCOMBINE_INSTCOMBINE_H

#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/PassManager.h"
#include "llvm/Pass.h"
#include "llvm/Support/Compiler.h"

namespace llvm {

static constexpr unsigned InstCombineDefaultMaxIterations = 1;

struct InstCombineOptions {
  // Verify that a fix point has been reached after MaxIterations.
  bool VerifyFixpoint = false;
  unsigned MaxIterations = InstCombineDefaultMaxIterations;
  // Only visit what changed since the last run and the instructions near that.
  // This can miss folds, so it is only for runs before one that visits
  // everything.
  bool OnlyChanged = false;

  InstCombineOptions() = default;

  InstCombineOptions &setVerifyFixpoint(bool Value) {
    VerifyFixpoint = Value;
    return *this;
  }

  InstCombineOptions &setMaxIterations(unsigned Value) {
    MaxIterations = Value;
    return *this;
  }

  InstCombineOptions &setOnlyChanged(bool Value) {
    OnlyChanged = Value;
    return *this;
  }

  /// A run that visits everything cannot be skipped after one that did not.
  bool isCompatibleWith(const InstCombineOptions &LastOpts) const {
    return OnlyChanged || !LastOpts.OnlyChanged;
  }
};

/// What the next InstCombine run with OnlyChanged compares with: the state at
/// the start of the last run. Other passes neither invalidate nor update it, as
/// it describes an earlier state of the IR.
struct InstCombineVisitsAnalysis
    : public AnalysisInfoMixin<InstCombineVisitsAnalysis> {
  struct Result {
    /// Indexed by Instruction::getNumber(). Empty if there is no earlier run to
    /// compare with.
    SmallVector<uint64_t, 0> Fingerprints;
    AttributeList Attributes;

    bool invalidate(Function &, const PreservedAnalyses &PA,
                    FunctionAnalysisManager::Invalidator &) {
      return !PA.getChecker<InstCombineVisitsAnalysis>()
                  .preservedWhenStateless();
    }
  };

  LLVM_ABI static AnalysisKey Key;
  Result run(Function &, FunctionAnalysisManager &) { return Result(); }
};

class InstCombinePass : public OptionalPassInfoMixin<InstCombinePass> {
private:
  InstCombineOptions Options;
  static char ID;

public:
  LLVM_ABI explicit InstCombinePass(InstCombineOptions Opts = {});
  LLVM_ABI void
  printPipeline(raw_ostream &OS,
                function_ref<StringRef(StringRef)> MapClassName2PassName);

  LLVM_ABI PreservedAnalyses run(Function &F, FunctionAnalysisManager &AM);
};

/// The legacy pass manager's instcombine pass.
///
/// This is a basic whole-function wrapper around the instcombine utility. It
/// will try to combine all instructions in the function.
class LLVM_ABI InstructionCombiningPass : public FunctionPass {
public:
  static char ID; // Pass identification, replacement for typeid

  explicit InstructionCombiningPass();

  void getAnalysisUsage(AnalysisUsage &AU) const override;
  bool runOnFunction(Function &F) override;
};

//===----------------------------------------------------------------------===//
//
// InstructionCombining - Combine instructions to form fewer, simple
// instructions. This pass does not modify the CFG, and has a tendency to make
// instructions dead, so a subsequent DCE pass is useful.
//
// This pass combines things like:
//    %Y = add int 1, %X
//    %Z = add int 1, %Y
// into:
//    %Z = add int 2, %X
//
LLVM_ABI FunctionPass *createInstructionCombiningPass();
} // namespace llvm

#endif
