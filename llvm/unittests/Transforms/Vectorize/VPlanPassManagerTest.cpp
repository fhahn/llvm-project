//===- llvm/unittest/Transforms/Vectorize/VPlanPassManagerTest.cpp --------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "../lib/Transforms/Vectorize/VPlan.h"
#include "../lib/Transforms/Vectorize/VPlanHelpers.h"
#include "../lib/Transforms/Vectorize/VPlanTransforms.h"
#include "VPlanTestBase.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/Sequence.h"
#include "gtest/gtest.h"

namespace llvm {
namespace {

using Names = std::vector<std::string>;

/// Tests running pipelines on copies of a VPlan. VPlans are identified by the
/// name of their loop region, to which splitting passes append a suffix.
class VPlanPassManagerTest : public VPlanTestIRBase {
protected:
  /// Adds the passes of a pipeline building VPlans for a range of VFs.
  using AddPassesFn = function_ref<void(VPlanPassManager &, VFRange &)>;

  VPlanPtr InitialPlan;
  /// Names of the VPlans the log pass ran on.
  Names Log;

  void SetUp() override {
    const char *ModuleString =
        "define void @f(i64 %N) {\n"
        "entry:\n"
        "  br label %loop\n"
        "loop:\n"
        "  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]\n"
        "  %iv.next = add i64 %iv, 1\n"
        "  %exitcond = icmp ne i64 %iv.next, %N\n"
        "  br i1 %exitcond, label %loop, label %exit\n"
        "exit:\n"
        "  ret void\n"
        "}\n";
    Function *F = parseModule(ModuleString).getFunction("f");
    InitialPlan = buildVPlan(F->getEntryBlock().getSingleSuccessor());
    InitialPlan->getVectorLoopRegion()->setName("A");
  }

  static const std::string &getName(const VPlan &Plan) {
    return Plan.getVectorLoopRegion()->getName();
  }

  /// Return a copy of \p Plan with \p Suffix appended to its name.
  static VPlanPtr split(VPlan &Plan, StringRef Suffix) {
    VPlanPtr NewPlan(Plan.duplicate());
    NewPlan->getVectorLoopRegion()->setName(getName(Plan) + Suffix);
    return NewPlan;
  }

  /// If the name of \p Plan ends with \p Suffix, clamp \p Range to not contain
  /// both VFs smaller than \p MinVF and others.
  static void clamp(VPlan &Plan, VFRange &Range, StringRef Suffix,
                    unsigned MinVF) {
    ElementCount EC = ElementCount::getFixed(MinVF);
    if (StringRef(getName(Plan)).ends_with(Suffix) &&
        ElementCount::isKnownLT(Range.Start, EC) &&
        ElementCount::isKnownLT(EC, Range.End))
      Range.End = EC;
  }

  static void addVFs(VPlan &Plan, VFRange &Range) {
    for (ElementCount VF : Range)
      Plan.addVF(VF);
  }

  /// Fail for VPlans whose name ends with \p Suffix.
  static bool failFor(VPlan &Plan, StringRef Suffix) {
    return !StringRef(getName(Plan)).ends_with(Suffix);
  }

  static void log(VPlan &Plan, Names &Log) { Log.push_back(getName(Plan)); }

  SmallVector<VPlanPtr> run(const VPlanPassManager &PM) {
    return PM.run(VPlanPtr(InitialPlan->duplicate()));
  }

  /// Run the pipeline set up by \p AddPasses until all VFs from 1 to 16 are
  /// covered. Returns the names of the VPlans with their VFs, sorted by name
  /// and first VF.
  Names build(AddPassesFn AddPasses) {
    ElementCount End = ElementCount::getFixed(32);
    SmallVector<std::pair<std::string, SmallVector<unsigned>>> Built;
    VFRange Range(ElementCount::getFixed(1), End);
    VPlanPassManager PM;
    AddPasses(PM, Range);
    for (; !Range.isEmpty(); Range = {Range.End, End}) {
      for (VPlanPtr &Plan : run(PM)) {
        SmallVector<unsigned> VFs;
        for (ElementCount PlanVF : Plan->vectorFactors())
          VFs.push_back(PlanVF.getFixedValue());
        Built.emplace_back(getName(*Plan), VFs);
      }
    }
    llvm::sort(Built);
    Names Result;
    for (const auto &[Name, VFs] : Built) {
      raw_string_ostream OS(Result.emplace_back(Name + " "));
      interleave(VFs, OS, ",");
    }
    return Result;
  }
};

// The VFs of all VPlans of a run are the same, independent of where the VPlan
// is split and of the VPlan for which the range is clamped.
TEST_F(VPlanPassManagerTest, SplitAtAnyPoint) {
  for (unsigned SplitAt : seq(5)) {
    SCOPED_TRACE(SplitAt);
    auto AddPasses = [SplitAt](VPlanPassManager &PM, VFRange &Range) {
      auto MaybeSplit = [&](unsigned Pos) {
        if (Pos == SplitAt)
          PM.addPass(VPLAN_PASS(split, Plan, "B"));
      };
      MaybeSplit(0);
      PM.addPass(VPLAN_PASS(clamp, Plan, Range, "A", 8));
      MaybeSplit(1);
      PM.addPass(VPLAN_PASS(clamp, Plan, Range, "", 2));
      MaybeSplit(2);
      PM.addPass(VPLAN_PASS(clamp, Plan, Range, "A", 4));
      MaybeSplit(3);
      PM.addPass(VPLAN_PASS(addVFs, Plan, Range));
      MaybeSplit(4);
    };
    EXPECT_EQ(build(AddPasses), (Names{"A 1", "A 2", "A 4", "A 8,16", "AB 1",
                                       "AB 2", "AB 4", "AB 8,16"}));
  }
}

// Passes after a splitting pass run on both VPlans, including further splitting
// passes. Each pass runs on all VPlans before the next one.
TEST_F(VPlanPassManagerTest, MultipleSplits) {
  auto AddPasses = [this](VPlanPassManager &PM, VFRange &Range) {
    PM.addPass(VPLAN_PASS(split, Plan, "B"));
    PM.addPass(VPLAN_PASS(clamp, Plan, Range, "B", 2));
    PM.addPass(VPLAN_PASS(split, Plan, "C"));
    PM.addPass(VPLAN_PASS(clamp, Plan, Range, "BC", 8));
    PM.addPass(VPLAN_PASS(addVFs, Plan, Range));
    PM.addPass(VPLAN_PASS(log, Plan, Log));
  };
  EXPECT_EQ(build(AddPasses), (Names{"A 1", "A 2,4", "A 8,16", "AB 1", "AB 2,4",
                                     "AB 8,16", "ABC 1", "ABC 2,4", "ABC 8,16",
                                     "AC 1", "AC 2,4", "AC 8,16"}));
  // The VPlans of the first range.
  Log.resize(4);
  EXPECT_EQ(Log, (Names{"A", "AB", "AC", "ABC"}));
}

// Dropping a VPlan keeps the others. The range may have been clamped for the
// dropped VPlan.
TEST_F(VPlanPassManagerTest, DropVPlan) {
  for (StringRef Dropped : {"A", "B"}) {
    SCOPED_TRACE(Dropped);
    Log.clear();
    auto AddPasses = [&](VPlanPassManager &PM, VFRange &Range) {
      PM.addPass(VPLAN_PASS(split, Plan, "B"));
      PM.addPass(VPLAN_PASS(clamp, Plan, Range, Dropped, 4));
      PM.addFalliblePass(VPLAN_PASS(failFor, Plan, Dropped));
      PM.addPass(VPLAN_PASS(addVFs, Plan, Range));
      PM.addPass(VPLAN_PASS(log, Plan, Log));
    };
    std::string Kept = Dropped == "A" ? "AB" : "A";
    EXPECT_EQ(build(AddPasses), (Names{Kept + " 1,2", Kept + " 4,8,16"}));
    EXPECT_EQ(Log, (Names{Kept, Kept}));
  }
}

// The range is also clamped if all VPlans are dropped.
TEST_F(VPlanPassManagerTest, DropAllVPlans) {
  auto AddPasses = [this](VPlanPassManager &PM, VFRange &Range) {
    PM.addPass(VPLAN_PASS(clamp, Plan, Range, "A", 4));
    PM.addPass(VPLAN_PASS(split, Plan, "B"));
    PM.addPass(VPLAN_PASS(log, Plan, Log));
    PM.addFalliblePass(VPLAN_PASS(failFor, Plan, ""));
    PM.addPass(VPLAN_PASS(addVFs, Plan, Range));
  };
  EXPECT_EQ(build(AddPasses), Names());
  EXPECT_EQ(Log, (Names{"A", "AB", "A", "AB"}));
}

// Pipelines do not need a range of VFs.
TEST_F(VPlanPassManagerTest, SplitWithoutVFs) {
  VPlanPassManager PM;
  PM.addPass(VPLAN_PASS(split, Plan, "B"));
  PM.addFalliblePass(VPLAN_PASS(failFor, Plan, "A"));
  PM.addPass(VPLAN_PASS(split, Plan, "C"));
  PM.addPass(VPLAN_PASS(log, Plan, Log));
  EXPECT_EQ(run(PM).size(), 2u);
  EXPECT_EQ(Log, (Names{"AB", "ABC"}));
}

} // namespace
} // namespace llvm
