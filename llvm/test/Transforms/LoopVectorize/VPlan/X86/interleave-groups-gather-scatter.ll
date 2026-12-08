; RUN: opt -passes=loop-vectorize -force-vector-width=4 -force-vector-interleave=1 \
; RUN:     -enable-masked-interleaved-mem-accesses -mtriple=x86_64-- -disable-output \
; RUN:     -vplan-print-before=hoistPredicatedLoads %s 2>&1 | FileCheck %s
; RUN: opt -passes=loop-vectorize -vectorizer-maximize-bandwidth -mtriple=x86_64-- -disable-output \
; RUN:     -vplan-print-before=hoistPredicatedLoads %s 2>&1 | FileCheck --check-prefix=MAX-BW %s
; RUN: opt -passes=loop-vectorize -force-vector-width=8 \
; RUN:     -epilogue-vectorization-force-VF=4 -mtriple=x86_64-- -disable-output \
; RUN:     -debug-only=loop-vectorize %s 2>&1 | FileCheck --check-prefix=COSTS %s
; RUN: opt -passes=loop-vectorize -force-vector-width=4 -force-vector-interleave=3 \
; RUN:     -enable-masked-interleaved-mem-accesses -tail-folding-policy=must-fold-tail \
; RUN:     -mtriple=x86_64-- -disable-output -vplan-print-before=hoistPredicatedLoads \
; RUN:     %s 2>&1 | FileCheck --check-prefix=FOLD %s
; REQUIRES: asserts

; hoistPredicatedLoads is the first pass run on the original VPlan and copies.
; With a user VF, only VFs of several VPlans are costed.
; With IC 3, the tail is folded and all members are masked, so no copies are
; added.

@src = global [4095 x i64] zeroinitializer, align 8

; The cost model chooses gathers and scatters for both interleave groups. The
; load of the last member may access @src out of bounds and is masked, so the
; alternative plan only forms the interleave group of the stores.
define void @load_group_with_masked_member(ptr noalias %dst, ptr noalias %c) #0 {
; CHECK-LABEL: VPlan for loop in 'load_group_with_masked_member' before VPlanTransforms::hoistPredicatedLoads{{$}}
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, align 8
; CHECK:         WIDEN ir<%l.3> = load ir<%gep.src.3>, ir<%cmp>, align 8
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%p.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.1>, ir<%p.1>, align 8
; CHECK:         WIDEN store ir<%gep.dst.2>, ir<%p.2>, align 8
; CHECK:         WIDEN store ir<%gep.dst.3>, ir<%p.3>, align 8
; CHECK-NOT:     INTERLEAVE-GROUP
; CHECK-LABEL: VPlan for loop in 'load_group_with_masked_member' before VPlanTransforms::hoistPredicatedLoads@2
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, align 8
; CHECK:         WIDEN ir<%l.3> = load ir<%gep.src.3>, ir<%cmp>, align 8
; CHECK:         INTERLEAVE-GROUP with factor 4, ir<%gep.dst.0>
; CHECK-NOT:     INTERLEAVE-GROUP
; CHECK-NOT:     VPlan for loop in 'load_group_with_masked_member'
;
; COSTS-LABEL: LV: Checking a loop in 'load_group_with_masked_member'
; COSTS:       LV: Scalar loop costs:
; COSTS-NOT:   for VF 8
; COSTS:       Cost for VF 4:
; COSTS-NOT:   for VF 8
; COSTS:       Cost for VF 4:
;
; FOLD-LABEL: VPlan for loop in 'load_group_with_masked_member' before VPlanTransforms::hoistPredicatedLoads{{$}}
; FOLD:         WIDEN store ir<%gep.dst.0>, ir<%p.0>, vp<{{%.+}}>, align 8
; FOLD-NOT:     VPlan for loop in 'load_group_with_masked_member'
;
entry:
  br label %loop.header

loop.header:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop.latch ]
  %gep.c = getelementptr inbounds i8, ptr %c, i64 %iv
  %l.c = load i8, ptr %gep.c, align 1
  %cmp = icmp ne i8 %l.c, 0
  %base = shl nuw nsw i64 %iv, 2
  %off.1 = or disjoint i64 %base, 1
  %off.2 = or disjoint i64 %base, 2
  %off.3 = or disjoint i64 %base, 3
  br i1 %cmp, label %then, label %loop.latch

then:
  %gep.src.0 = getelementptr inbounds nuw i64, ptr @src, i64 %base
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw i64, ptr @src, i64 %off.1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw i64, ptr @src, i64 %off.2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw i64, ptr @src, i64 %off.3
  %l.3 = load i64, ptr %gep.src.3, align 8
  br label %loop.latch

loop.latch:
  %p.0 = phi i64 [ %l.0, %then ], [ 0, %loop.header ]
  %p.1 = phi i64 [ %l.1, %then ], [ 0, %loop.header ]
  %p.2 = phi i64 [ %l.2, %then ], [ 0, %loop.header ]
  %p.3 = phi i64 [ %l.3, %then ], [ 0, %loop.header ]
  %gep.dst.0 = getelementptr inbounds nuw i64, ptr %dst, i64 %base
  store i64 %p.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.1
  store i64 %p.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.2
  store i64 %p.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.3
  store i64 %p.3, ptr %gep.dst.3, align 8
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop.header

exit:
  ret void
}

; The cost model chooses gathers and scatters for both interleave groups. Their
; members have different types, so no alternative plan is built.
define void @groups_with_different_member_types(ptr noalias %dst, ptr noalias %src) #0 {
; CHECK-LABEL: VPlan for loop in 'groups_with_different_member_types' before VPlanTransforms::hoistPredicatedLoads{{$}}
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, align 8
; CHECK:         WIDEN ir<%l.3> = load ir<%gep.src.3>, align 8
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%l.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.1>, ir<%l.1>, align 8
; CHECK:         WIDEN store ir<%gep.dst.2>, ir<%l.2>, align 8
; CHECK:         WIDEN store ir<%gep.dst.3>, ir<%l.3>, align 8
; CHECK-NOT:     VPlan for loop in 'groups_with_different_member_types'
;
; COSTS-LABEL: LV: Checking a loop in 'groups_with_different_member_types'
; COSTS-NOT:   LV: Scalar loop costs
; COSTS:       LV: Vectorizing: innermost loop.
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %base = shl nuw nsw i64 %iv, 2
  %off.1 = or disjoint i64 %base, 1
  %off.2 = or disjoint i64 %base, 2
  %off.3 = or disjoint i64 %base, 3
  %gep.src.0 = getelementptr inbounds nuw i64, ptr %src, i64 %base
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw i64, ptr %src, i64 %off.1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw i64, ptr %src, i64 %off.2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw i64, ptr %src, i64 %off.3
  %l.3 = load double, ptr %gep.src.3, align 8
  %gep.dst.0 = getelementptr inbounds nuw i64, ptr %dst, i64 %base
  store i64 %l.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.1
  store i64 %l.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.2
  store i64 %l.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.3
  store double %l.3, ptr %gep.dst.3, align 8
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

; The cost model chooses gathers and scatters for both interleave groups. Their
; factor does not match VF 4, so no alternative plan is built.
define void @groups_with_factor_8(ptr noalias %dst, ptr noalias %src) #0 {
; CHECK-LABEL: VPlan for loop in 'groups_with_factor_8' before VPlanTransforms::hoistPredicatedLoads{{$}}
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.7> = load ir<%gep.src.7>, align 8
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%l.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.7>, ir<%l.7>, align 8
; CHECK-NOT:     VPlan for loop in 'groups_with_factor_8'
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %base = shl nuw nsw i64 %iv, 3
  %off.1 = or disjoint i64 %base, 1
  %off.2 = or disjoint i64 %base, 2
  %off.3 = or disjoint i64 %base, 3
  %off.4 = or disjoint i64 %base, 4
  %off.5 = or disjoint i64 %base, 5
  %off.6 = or disjoint i64 %base, 6
  %off.7 = or disjoint i64 %base, 7
  %gep.src.0 = getelementptr inbounds nuw i64, ptr %src, i64 %base
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw i64, ptr %src, i64 %off.1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw i64, ptr %src, i64 %off.2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw i64, ptr %src, i64 %off.3
  %l.3 = load i64, ptr %gep.src.3, align 8
  %gep.src.4 = getelementptr inbounds nuw i64, ptr %src, i64 %off.4
  %l.4 = load i64, ptr %gep.src.4, align 8
  %gep.src.5 = getelementptr inbounds nuw i64, ptr %src, i64 %off.5
  %l.5 = load i64, ptr %gep.src.5, align 8
  %gep.src.6 = getelementptr inbounds nuw i64, ptr %src, i64 %off.6
  %l.6 = load i64, ptr %gep.src.6, align 8
  %gep.src.7 = getelementptr inbounds nuw i64, ptr %src, i64 %off.7
  %l.7 = load i64, ptr %gep.src.7, align 8
  %gep.dst.0 = getelementptr inbounds nuw i64, ptr %dst, i64 %base
  store i64 %l.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.1
  store i64 %l.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.2
  store i64 %l.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.3
  store i64 %l.3, ptr %gep.dst.3, align 8
  %gep.dst.4 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.4
  store i64 %l.4, ptr %gep.dst.4, align 8
  %gep.dst.5 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.5
  store i64 %l.5, ptr %gep.dst.5, align 8
  %gep.dst.6 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.6
  store i64 %l.6, ptr %gep.dst.6, align 8
  %gep.dst.7 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.7
  store i64 %l.7, ptr %gep.dst.7, align 8
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

; The cost model chooses scatters for both interleave groups. The group with
; factor 4 could be narrowed for VF 4 and the group with factor 8 for VF 8, so
; an alternative plan is built for each of the two VFs.
define void @groups_with_factor_4_and_8(ptr noalias %dst.a, ptr noalias %dst.b, ptr noalias %src) #0 {
; MAX-BW-LABEL: VPlan for loop in 'groups_with_factor_4_and_8' before VPlanTransforms::hoistPredicatedLoads@3
; MAX-BW-NEXT:  VPlan 'Initial VPlan for VF={4,8},UF>=1' {
; MAX-BW:         WIDEN store ir<%gep.a.0>, ir<%l>, align 8
; MAX-BW:         WIDEN store ir<%gep.b.0>, ir<%t>, align 4
; MAX-BW-NOT:     INTERLEAVE-GROUP
; MAX-BW-LABEL: VPlan for loop in 'groups_with_factor_4_and_8' before VPlanTransforms::hoistPredicatedLoads@4
; MAX-BW-NEXT:  VPlan 'Initial VPlan for VF={8},UF>=1' {
; MAX-BW:         WIDEN store ir<%gep.a.0>, ir<%l>, align 8
; MAX-BW:         INTERLEAVE-GROUP with factor 8, ir<%gep.b.0>
; MAX-BW-NOT:     INTERLEAVE-GROUP
; MAX-BW-LABEL: VPlan for loop in 'groups_with_factor_4_and_8' before VPlanTransforms::hoistPredicatedLoads@5
; MAX-BW-NEXT:  VPlan 'Initial VPlan for VF={4},UF>=1' {
; MAX-BW:         INTERLEAVE-GROUP with factor 4, ir<%gep.a.0>
; MAX-BW:         WIDEN store ir<%gep.b.0>, ir<%t>, align 4
; MAX-BW-NOT:     VPlan for loop in 'groups_with_factor_4_and_8'
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %gep.src = getelementptr inbounds nuw i64, ptr %src, i64 %iv
  %l = load i64, ptr %gep.src, align 8
  %t = trunc i64 %l to i32
  %base.a = shl nuw nsw i64 %iv, 2
  %gep.a.0 = getelementptr inbounds nuw i64, ptr %dst.a, i64 %base.a
  store i64 %l, ptr %gep.a.0, align 8
  %off.a.1 = or disjoint i64 %base.a, 1
  %gep.a.1 = getelementptr inbounds nuw i64, ptr %dst.a, i64 %off.a.1
  store i64 %l, ptr %gep.a.1, align 8
  %off.a.2 = or disjoint i64 %base.a, 2
  %gep.a.2 = getelementptr inbounds nuw i64, ptr %dst.a, i64 %off.a.2
  store i64 %l, ptr %gep.a.2, align 8
  %off.a.3 = or disjoint i64 %base.a, 3
  %gep.a.3 = getelementptr inbounds nuw i64, ptr %dst.a, i64 %off.a.3
  store i64 %l, ptr %gep.a.3, align 8
  %base.b = shl nuw nsw i64 %iv, 3
  %gep.b.0 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %base.b
  store i32 %t, ptr %gep.b.0, align 4
  %off.b.1 = or disjoint i64 %base.b, 1
  %gep.b.1 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %off.b.1
  store i32 %t, ptr %gep.b.1, align 4
  %off.b.2 = or disjoint i64 %base.b, 2
  %gep.b.2 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %off.b.2
  store i32 %t, ptr %gep.b.2, align 4
  %off.b.3 = or disjoint i64 %base.b, 3
  %gep.b.3 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %off.b.3
  store i32 %t, ptr %gep.b.3, align 4
  %off.b.4 = or disjoint i64 %base.b, 4
  %gep.b.4 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %off.b.4
  store i32 %t, ptr %gep.b.4, align 4
  %off.b.5 = or disjoint i64 %base.b, 5
  %gep.b.5 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %off.b.5
  store i32 %t, ptr %gep.b.5, align 4
  %off.b.6 = or disjoint i64 %base.b, 6
  %gep.b.6 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %off.b.6
  store i32 %t, ptr %gep.b.6, align 4
  %off.b.7 = or disjoint i64 %base.b, 7
  %gep.b.7 = getelementptr inbounds nuw i32, ptr %dst.b, i64 %off.b.7
  store i32 %t, ptr %gep.b.7, align 4
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

; The cost model chooses gathers and scatters for both interleave groups and an
; alternative plan is built. With optsize, neither plan is costed, as both have
; replicate regions, and the plan with gathers and scatters is kept.
define void @groups_with_predicated_udiv_optsize(ptr noalias %dst, ptr noalias %src, ptr noalias %c, ptr noalias %dst.d) #1 {
; CHECK-LABEL: VPlan for loop in 'groups_with_predicated_udiv_optsize' before VPlanTransforms::hoistPredicatedLoads{{$}}
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%l.0>, align 8
; CHECK-NOT:     INTERLEAVE-GROUP
; CHECK-LABEL: VPlan for loop in 'groups_with_predicated_udiv_optsize' before VPlanTransforms::hoistPredicatedLoads@2
; CHECK:         INTERLEAVE-GROUP with factor 4, ir<%gep.src.0>
; CHECK:         INTERLEAVE-GROUP with factor 4, ir<%gep.dst.0>
; CHECK:         REPLICATE ir<%d> = udiv ir<1000>, ir<%l.c>
; CHECK-NOT:     VPlan for loop in 'groups_with_predicated_udiv_optsize'
;
entry:
  br label %loop.header

loop.header:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop.latch ]
  %base = shl nuw nsw i64 %iv, 2
  %off.1 = or disjoint i64 %base, 1
  %off.2 = or disjoint i64 %base, 2
  %off.3 = or disjoint i64 %base, 3
  %gep.src.0 = getelementptr inbounds nuw i64, ptr %src, i64 %base
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw i64, ptr %src, i64 %off.1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw i64, ptr %src, i64 %off.2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw i64, ptr %src, i64 %off.3
  %l.3 = load i64, ptr %gep.src.3, align 8
  %gep.dst.0 = getelementptr inbounds nuw i64, ptr %dst, i64 %base
  store i64 %l.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.1
  store i64 %l.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.2
  store i64 %l.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw i64, ptr %dst, i64 %off.3
  store i64 %l.3, ptr %gep.dst.3, align 8
  %gep.c = getelementptr inbounds nuw i64, ptr %c, i64 %iv
  %l.c = load i64, ptr %gep.c, align 8
  %cmp = icmp ne i64 %l.c, 0
  br i1 %cmp, label %then, label %loop.latch

then:
  %d = udiv i64 1000, %l.c
  %gep.d = getelementptr inbounds nuw i64, ptr %dst.d, i64 %iv
  store i64 %d, ptr %gep.d, align 8
  br label %loop.latch

loop.latch:
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop.header

exit:
  ret void
}

attributes #0 = { "min-legal-vector-width"="0" "target-cpu"="skylake-avx512" }
attributes #1 = { optsize "min-legal-vector-width"="0" "target-cpu"="skylake-avx512" }
