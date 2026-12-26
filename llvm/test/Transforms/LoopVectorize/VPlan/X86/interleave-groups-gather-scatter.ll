; RUN: opt -passes=loop-vectorize -force-vector-interleave=1 \
; RUN:     -enable-masked-interleaved-mem-accesses -mtriple=x86_64-- -disable-output \
; RUN:     -vplan-print-before=hoistPredicatedLoads %s 2>&1 | FileCheck %s
; RUN: opt -passes=loop-vectorize -vectorizer-maximize-bandwidth -mtriple=x86_64-- -disable-output \
; RUN:     -vplan-print-before=hoistPredicatedLoads %s 2>&1 | FileCheck --check-prefix=MAX-BW %s
; RUN: opt -passes=loop-vectorize -force-vector-width=4 -force-target-instruction-cost=0 \
; RUN:     -mtriple=x86_64-- -S %s | FileCheck --check-prefix=SAME-COST %s

; Print before hoistPredicatedLoads, which runs on all VPlans after interleave
; groups have been formed, including multiple ones for a VF.

; The cost model chooses gathers and scatters for both interleave groups. The
; loads are masked, so no second VPlan with the store group formed is built.
define void @load_group_with_masked_members(ptr noalias %dst, ptr noalias %src, ptr noalias %c) #0 {
; CHECK-LABEL: VPlan for loop in 'load_group_with_masked_members' before VPlanTransforms::hoistPredicatedLoads@3
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={4},UF>=1' {
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, ir<%cmp>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, ir<%cmp>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, ir<%cmp>, align 8
; CHECK:         WIDEN ir<%l.3> = load ir<%gep.src.3>, ir<%cmp>, align 8
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%p.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.1>, ir<%p.1>, align 8
; CHECK:         WIDEN store ir<%gep.dst.2>, ir<%p.2>, align 8
; CHECK:         WIDEN store ir<%gep.dst.3>, ir<%p.3>, align 8
; CHECK-NOT:     INTERLEAVE-GROUP
; CHECK:       scalar.ph:
; CHECK-NOT:     VPlan for loop in 'load_group_with_masked_members'
;
entry:
  br label %loop.header

loop.header:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop.latch ]
  %gep.c = getelementptr inbounds i8, ptr %c, i64 %iv
  %l.c = load i8, ptr %gep.c, align 1
  %cmp = icmp ne i8 %l.c, 0
  br i1 %cmp, label %then, label %loop.latch

then:
  %gep.src.0 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 0
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 3
  %l.3 = load i64, ptr %gep.src.3, align 8
  br label %loop.latch

loop.latch:
  %p.0 = phi i64 [ %l.0, %then ], [ 0, %loop.header ]
  %p.1 = phi i64 [ %l.1, %then ], [ 0, %loop.header ]
  %p.2 = phi i64 [ %l.2, %then ], [ 0, %loop.header ]
  %p.3 = phi i64 [ %l.3, %then ], [ 0, %loop.header ]
  %gep.dst.0 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 0
  store i64 %p.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 1
  store i64 %p.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 2
  store i64 %p.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 3
  store i64 %p.3, ptr %gep.dst.3, align 8
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop.header

exit:
  ret void
}

; The cost model chooses gathers and scatters for both interleave groups. Their
; members have different types, so no second VPlan is built.
define void @groups_with_different_member_types(ptr noalias %dst, ptr noalias %src) #0 {
; CHECK-LABEL: VPlan for loop in 'groups_with_different_member_types' before VPlanTransforms::hoistPredicatedLoads@3
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={4},UF>=1' {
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
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %gep.src.0 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 0
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 3
  %l.3 = load double, ptr %gep.src.3, align 8
  %gep.dst.0 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 0
  store i64 %l.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 1
  store i64 %l.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 2
  store i64 %l.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 3
  store double %l.3, ptr %gep.dst.3, align 8
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

; The cost model chooses gathers and scatters for both interleave groups. The
; last member of the load group is not used and there is no recipe for it, so no
; second VPlan is built.
define void @load_group_with_unused_member(ptr noalias %dst, ptr noalias %src) #0 {
; CHECK-LABEL: VPlan for loop in 'load_group_with_unused_member' before VPlanTransforms::hoistPredicatedLoads@3
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={4},UF>=1' {
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, align 8
; CHECK-NOT:     ir<%l.3>
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%l.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.1>, ir<%l.1>, align 8
; CHECK:         WIDEN store ir<%gep.dst.2>, ir<%l.2>, align 8
; CHECK:         WIDEN store ir<%gep.dst.3>, ir<0>, align 8
; CHECK-NOT:     VPlan for loop in 'load_group_with_unused_member'
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %gep.src.0 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 0
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 3
  %l.3 = load i64, ptr %gep.src.3, align 8
  %gep.dst.0 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 0
  store i64 %l.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 1
  store i64 %l.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 2
  store i64 %l.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 3
  store i64 0, ptr %gep.dst.3, align 8
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

; The cost model chooses gathers for the interleave group. No second VPlan is
; built, as groups are not narrowed in loops with early exits.
define i64 @load_group_with_early_exit(ptr align 8 dereferenceable(32768) %src) #0 {
; CHECK-LABEL: VPlan for loop in 'load_group_with_early_exit' before VPlanTransforms::hoistPredicatedLoads@3
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={4},UF>=1' {
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, align 8
; CHECK:         WIDEN ir<%l.3> = load ir<%gep.src.3>, align 8
; CHECK:         EMIT branch-on-two-conds
; CHECK-NOT:     VPlan for loop in 'load_group_with_early_exit'
;
entry:
  br label %loop.header

loop.header:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop.latch ]
  %gep.src.0 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 0
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 3
  %l.3 = load i64, ptr %gep.src.3, align 8
  %add.0 = add i64 %l.0, %l.1
  %add.1 = add i64 %l.2, %l.3
  %cmp = icmp eq i64 %add.0, %add.1
  br i1 %cmp, label %exit, label %loop.latch

loop.latch:
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop.header

exit:
  %res = phi i64 [ %iv, %loop.header ], [ 1024, %loop.latch ]
  ret i64 %res
}

; The cost model chooses gathers and scatters for both interleave groups and
; scalarizes the conditional store. A second VPlan with the groups formed is
; built.
define void @groups_with_predicated_store(ptr noalias %dst, ptr noalias %src, ptr noalias %c) #1 {
; CHECK-LABEL: VPlan for loop in 'groups_with_predicated_store' before VPlanTransforms::hoistPredicatedLoads@3
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={4},UF>=1' {
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, align 8
; CHECK:         WIDEN ir<%l.3> = load ir<%gep.src.3>, align 8
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%l.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.1>, ir<%l.1>, align 8
; CHECK:         WIDEN store ir<%gep.dst.2>, ir<%l.2>, align 8
; CHECK:         WIDEN store ir<%gep.dst.3>, ir<%l.3>, align 8
; CHECK:         REPLICATE store ir<0>, ir<%gep.c>, ir<%cmp> (!vplan.execution.frequency
; CHECK-LABEL: VPlan for loop in 'groups_with_predicated_store' before VPlanTransforms::hoistPredicatedLoads@4
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={4},UF>=1' {
; CHECK:         INTERLEAVE-GROUP with factor 4, ir<%gep.src.0>
; CHECK:         INTERLEAVE-GROUP with factor 4, ir<%gep.dst.0>
; CHECK:         REPLICATE store ir<0>, ir<%gep.c>, ir<%cmp> (!vplan.execution.frequency
; CHECK-NOT:     VPlan for loop in 'groups_with_predicated_store'
;
; If both VPlans have the same cost and neither is narrowed, the first one is
; kept.
; SAME-COST-LABEL: define void @groups_with_predicated_store(
; SAME-COST-NOT:     ret void
; SAME-COST:         call void @llvm.masked.scatter
;
entry:
  br label %loop.header

loop.header:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop.latch ]
  %gep.src.0 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 0
  %l.0 = load i64, ptr %gep.src.0, align 8
  %gep.src.1 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 1
  %l.1 = load i64, ptr %gep.src.1, align 8
  %gep.src.2 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 2
  %l.2 = load i64, ptr %gep.src.2, align 8
  %gep.src.3 = getelementptr inbounds nuw [4 x i64], ptr %src, i64 %iv, i64 3
  %l.3 = load i64, ptr %gep.src.3, align 8
  %gep.dst.0 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 0
  store i64 %l.0, ptr %gep.dst.0, align 8
  %gep.dst.1 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 1
  store i64 %l.1, ptr %gep.dst.1, align 8
  %gep.dst.2 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 2
  store i64 %l.2, ptr %gep.dst.2, align 8
  %gep.dst.3 = getelementptr inbounds nuw [4 x i64], ptr %dst, i64 %iv, i64 3
  store i64 %l.3, ptr %gep.dst.3, align 8
  %gep.c = getelementptr inbounds i8, ptr %c, i64 %iv
  %l.c = load i8, ptr %gep.c, align 1
  %cmp = icmp sgt i8 %l.c, 5
  br i1 %cmp, label %then, label %loop.latch

then:
  store i8 0, ptr %gep.c, align 1
  br label %loop.latch

loop.latch:
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop.header

exit:
  ret void
}

; The cost model chooses scatters for both interleave groups. The shape of the
; group with factor 4 allows narrowing for VF 4, the one with factor 8 for VF 8.
; No second VPlan is built, as both must be narrowed for the same VF.
define void @groups_with_factor_4_and_8(ptr noalias %dst.a, ptr noalias %dst.b, ptr noalias %src) #0 {
; MAX-BW-LABEL: VPlan for loop in 'groups_with_factor_4_and_8' before VPlanTransforms::hoistPredicatedLoads@3
; MAX-BW-NEXT:  VPlan 'Initial VPlan for VF={4,8},UF>=1' {
; MAX-BW:         WIDEN store ir<%gep.a.0>, ir<%l>, align 8
; MAX-BW:         WIDEN store ir<%gep.b.0>, ir<%t>, align 4
; MAX-BW-NOT:     INTERLEAVE-GROUP
; MAX-BW-NOT:     VPlan for loop in 'groups_with_factor_4_and_8'
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %gep.src = getelementptr inbounds nuw i64, ptr %src, i64 %iv
  %l = load i64, ptr %gep.src, align 8
  %t = trunc i64 %l to i32
  %gep.a.0 = getelementptr inbounds nuw [4 x i64], ptr %dst.a, i64 %iv, i64 0
  store i64 %l, ptr %gep.a.0, align 8
  %gep.a.1 = getelementptr inbounds nuw [4 x i64], ptr %dst.a, i64 %iv, i64 1
  store i64 %l, ptr %gep.a.1, align 8
  %gep.a.2 = getelementptr inbounds nuw [4 x i64], ptr %dst.a, i64 %iv, i64 2
  store i64 %l, ptr %gep.a.2, align 8
  %gep.a.3 = getelementptr inbounds nuw [4 x i64], ptr %dst.a, i64 %iv, i64 3
  store i64 %l, ptr %gep.a.3, align 8
  %gep.b.0 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 0
  store i32 %t, ptr %gep.b.0, align 4
  %gep.b.1 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 1
  store i32 %t, ptr %gep.b.1, align 4
  %gep.b.2 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 2
  store i32 %t, ptr %gep.b.2, align 4
  %gep.b.3 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 3
  store i32 %t, ptr %gep.b.3, align 4
  %gep.b.4 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 4
  store i32 %t, ptr %gep.b.4, align 4
  %gep.b.5 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 5
  store i32 %t, ptr %gep.b.5, align 4
  %gep.b.6 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 6
  store i32 %t, ptr %gep.b.6, align 4
  %gep.b.7 = getelementptr inbounds nuw [8 x i32], ptr %dst.b, i64 %iv, i64 7
  store i32 %t, ptr %gep.b.7, align 4
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

attributes #0 = { "min-legal-vector-width"="0" "target-cpu"="skylake-avx512" }
attributes #1 = { "min-legal-vector-width"="0" "target-cpu"="skylake-avx512" "target-features"="-avx512bw" }
