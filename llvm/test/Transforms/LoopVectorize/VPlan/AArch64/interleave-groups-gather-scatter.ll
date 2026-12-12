; RUN: opt -passes=loop-vectorize -scalable-vectorization=preferred \
; RUN:     -force-vector-interleave=1 -max-interleave-group-factor=16 -mtriple=aarch64 \
; RUN:     -disable-output -vplan-print-before=hoistPredicatedLoads %s 2>&1 | FileCheck %s
; REQUIRES: asserts

; hoistPredicatedLoads runs on the original VPlan and all copies.

; For scalable VFs, the cost model chooses gathers and scatters for both
; interleave groups. Interleave groups with factor 16 are not supported for
; scalable VFs, so no alternative plan is built.
define void @scalable_groups_with_factor_16(ptr noalias %dst, ptr noalias %src, i64 %n) #0 {
; CHECK-LABEL: VPlan for loop in 'scalable_groups_with_factor_16' before VPlanTransforms::hoistPredicatedLoads@4
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={vscale x 2,vscale x 4,vscale x 8,vscale x 16},UF>=1' {
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 1
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%l.0>, align 1
; CHECK:         WIDEN ir<%l.15> = load ir<%gep.src.15>, align 1
; CHECK:         WIDEN store ir<%gep.dst.15>, ir<%l.15>, align 1
; CHECK-NOT:     VPlan for loop in 'scalable_groups_with_factor_16'
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %base = shl nuw nsw i64 %iv, 4
  %gep.src.0 = getelementptr inbounds nuw i8, ptr %src, i64 %base
  %l.0 = load i8, ptr %gep.src.0, align 1
  %gep.dst.0 = getelementptr inbounds nuw i8, ptr %dst, i64 %base
  store i8 %l.0, ptr %gep.dst.0, align 1
  %off.1 = or disjoint i64 %base, 1
  %gep.src.1 = getelementptr inbounds nuw i8, ptr %src, i64 %off.1
  %l.1 = load i8, ptr %gep.src.1, align 1
  %gep.dst.1 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.1
  store i8 %l.1, ptr %gep.dst.1, align 1
  %off.2 = or disjoint i64 %base, 2
  %gep.src.2 = getelementptr inbounds nuw i8, ptr %src, i64 %off.2
  %l.2 = load i8, ptr %gep.src.2, align 1
  %gep.dst.2 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.2
  store i8 %l.2, ptr %gep.dst.2, align 1
  %off.3 = or disjoint i64 %base, 3
  %gep.src.3 = getelementptr inbounds nuw i8, ptr %src, i64 %off.3
  %l.3 = load i8, ptr %gep.src.3, align 1
  %gep.dst.3 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.3
  store i8 %l.3, ptr %gep.dst.3, align 1
  %off.4 = or disjoint i64 %base, 4
  %gep.src.4 = getelementptr inbounds nuw i8, ptr %src, i64 %off.4
  %l.4 = load i8, ptr %gep.src.4, align 1
  %gep.dst.4 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.4
  store i8 %l.4, ptr %gep.dst.4, align 1
  %off.5 = or disjoint i64 %base, 5
  %gep.src.5 = getelementptr inbounds nuw i8, ptr %src, i64 %off.5
  %l.5 = load i8, ptr %gep.src.5, align 1
  %gep.dst.5 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.5
  store i8 %l.5, ptr %gep.dst.5, align 1
  %off.6 = or disjoint i64 %base, 6
  %gep.src.6 = getelementptr inbounds nuw i8, ptr %src, i64 %off.6
  %l.6 = load i8, ptr %gep.src.6, align 1
  %gep.dst.6 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.6
  store i8 %l.6, ptr %gep.dst.6, align 1
  %off.7 = or disjoint i64 %base, 7
  %gep.src.7 = getelementptr inbounds nuw i8, ptr %src, i64 %off.7
  %l.7 = load i8, ptr %gep.src.7, align 1
  %gep.dst.7 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.7
  store i8 %l.7, ptr %gep.dst.7, align 1
  %off.8 = or disjoint i64 %base, 8
  %gep.src.8 = getelementptr inbounds nuw i8, ptr %src, i64 %off.8
  %l.8 = load i8, ptr %gep.src.8, align 1
  %gep.dst.8 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.8
  store i8 %l.8, ptr %gep.dst.8, align 1
  %off.9 = or disjoint i64 %base, 9
  %gep.src.9 = getelementptr inbounds nuw i8, ptr %src, i64 %off.9
  %l.9 = load i8, ptr %gep.src.9, align 1
  %gep.dst.9 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.9
  store i8 %l.9, ptr %gep.dst.9, align 1
  %off.10 = or disjoint i64 %base, 10
  %gep.src.10 = getelementptr inbounds nuw i8, ptr %src, i64 %off.10
  %l.10 = load i8, ptr %gep.src.10, align 1
  %gep.dst.10 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.10
  store i8 %l.10, ptr %gep.dst.10, align 1
  %off.11 = or disjoint i64 %base, 11
  %gep.src.11 = getelementptr inbounds nuw i8, ptr %src, i64 %off.11
  %l.11 = load i8, ptr %gep.src.11, align 1
  %gep.dst.11 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.11
  store i8 %l.11, ptr %gep.dst.11, align 1
  %off.12 = or disjoint i64 %base, 12
  %gep.src.12 = getelementptr inbounds nuw i8, ptr %src, i64 %off.12
  %l.12 = load i8, ptr %gep.src.12, align 1
  %gep.dst.12 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.12
  store i8 %l.12, ptr %gep.dst.12, align 1
  %off.13 = or disjoint i64 %base, 13
  %gep.src.13 = getelementptr inbounds nuw i8, ptr %src, i64 %off.13
  %l.13 = load i8, ptr %gep.src.13, align 1
  %gep.dst.13 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.13
  store i8 %l.13, ptr %gep.dst.13, align 1
  %off.14 = or disjoint i64 %base, 14
  %gep.src.14 = getelementptr inbounds nuw i8, ptr %src, i64 %off.14
  %l.14 = load i8, ptr %gep.src.14, align 1
  %gep.dst.14 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.14
  store i8 %l.14, ptr %gep.dst.14, align 1
  %off.15 = or disjoint i64 %base, 15
  %gep.src.15 = getelementptr inbounds nuw i8, ptr %src, i64 %off.15
  %l.15 = load i8, ptr %gep.src.15, align 1
  %gep.dst.15 = getelementptr inbounds nuw i8, ptr %dst, i64 %off.15
  store i8 %l.15, ptr %gep.dst.15, align 1
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, %n
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

attributes #0 = { "target-features"="+sve" }
