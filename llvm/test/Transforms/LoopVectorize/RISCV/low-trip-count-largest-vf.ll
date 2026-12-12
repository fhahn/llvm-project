; RUN: opt -p loop-vectorize -mtriple riscv64 -mattr=+v \
; RUN:     -vectorizer-maximize-bandwidth -tail-folding-policy=dont-fold-tail \
; RUN:     -riscv-v-min-trip-count=64 -disable-output -debug-only=loop-vectorize \
; RUN:     %s 2>&1 | FileCheck %s
; REQUIRES: asserts

; With the trip count below the threshold, only the largest fixed and scalable
; VF over all VPlans are considered.

; The cost model chooses strided accesses over the interleave groups. The VPlans
; for VFs 2 to 8 and vscale x 1 to vscale x 4 are not considered. The
; alternative plan for vscale x 8 narrows the groups.
define void @vfs_in_multiple_vplans(ptr noalias %out, ptr noalias %in) vscale_range(2, 1024) {
; CHECK-LABEL: LV: Checking a loop in 'vfs_in_multiple_vplans'
; CHECK:       VPlan 'Initial VPlan for VF={2,4,8},UF>=1' {
; CHECK:       VPlan 'Initial VPlan for VF={16},UF>=1' {
; CHECK:       LV: Scalar loop costs:
; CHECK-NOT:   Cost for VF
; CHECK:       Cost for VF 16: 258
; CHECK-NOT:   Cost for VF
; CHECK:       Cost for VF vscale x 8: 258
; CHECK-NOT:   Cost for VF
; CHECK:       Cost for VF vscale x 8: 7
; CHECK-NEXT:  LV: Selecting VF: vscale x 8.
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %base = shl nuw nsw i64 %iv, 3
  %gep.in.0 = getelementptr inbounds nuw i16, ptr %in, i64 %base
  %l.0 = load i16, ptr %gep.in.0, align 2
  %gep.out.0 = getelementptr inbounds nuw i16, ptr %out, i64 %base
  store i16 %l.0, ptr %gep.out.0, align 2
  %off.1 = or disjoint i64 %base, 1
  %gep.in.1 = getelementptr inbounds nuw i16, ptr %in, i64 %off.1
  %l.1 = load i16, ptr %gep.in.1, align 2
  %gep.out.1 = getelementptr inbounds nuw i16, ptr %out, i64 %off.1
  store i16 %l.1, ptr %gep.out.1, align 2
  %off.2 = or disjoint i64 %base, 2
  %gep.in.2 = getelementptr inbounds nuw i16, ptr %in, i64 %off.2
  %l.2 = load i16, ptr %gep.in.2, align 2
  %gep.out.2 = getelementptr inbounds nuw i16, ptr %out, i64 %off.2
  store i16 %l.2, ptr %gep.out.2, align 2
  %off.3 = or disjoint i64 %base, 3
  %gep.in.3 = getelementptr inbounds nuw i16, ptr %in, i64 %off.3
  %l.3 = load i16, ptr %gep.in.3, align 2
  %gep.out.3 = getelementptr inbounds nuw i16, ptr %out, i64 %off.3
  store i16 %l.3, ptr %gep.out.3, align 2
  %off.4 = or disjoint i64 %base, 4
  %gep.in.4 = getelementptr inbounds nuw i16, ptr %in, i64 %off.4
  %l.4 = load i16, ptr %gep.in.4, align 2
  %gep.out.4 = getelementptr inbounds nuw i16, ptr %out, i64 %off.4
  store i16 %l.4, ptr %gep.out.4, align 2
  %off.5 = or disjoint i64 %base, 5
  %gep.in.5 = getelementptr inbounds nuw i16, ptr %in, i64 %off.5
  %l.5 = load i16, ptr %gep.in.5, align 2
  %gep.out.5 = getelementptr inbounds nuw i16, ptr %out, i64 %off.5
  store i16 %l.5, ptr %gep.out.5, align 2
  %off.6 = or disjoint i64 %base, 6
  %gep.in.6 = getelementptr inbounds nuw i16, ptr %in, i64 %off.6
  %l.6 = load i16, ptr %gep.in.6, align 2
  %gep.out.6 = getelementptr inbounds nuw i16, ptr %out, i64 %off.6
  store i16 %l.6, ptr %gep.out.6, align 2
  %off.7 = or disjoint i64 %base, 7
  %gep.in.7 = getelementptr inbounds nuw i16, ptr %in, i64 %off.7
  %l.7 = load i16, ptr %gep.in.7, align 2
  %gep.out.7 = getelementptr inbounds nuw i16, ptr %out, i64 %off.7
  store i16 %l.7, ptr %gep.out.7, align 2
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 64
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

; The i8 load makes vscale x 16 the largest VF, so the alternative plan for
; vscale x 8 is not considered.
define void @copy_below_largest_vf(ptr noalias %out, ptr noalias %in, ptr noalias %p) vscale_range(2, 2) {
; CHECK-LABEL: LV: Checking a loop in 'copy_below_largest_vf'
; CHECK:       VPlan 'Initial VPlan for VF={vscale x 8,vscale x 16},UF>=1' {
; CHECK:       VPlan 'Initial VPlan for VF={vscale x 8},UF>=1' {
; CHECK:         INTERLEAVE-GROUP with factor 8
; CHECK:       LV: Scalar loop costs:
; CHECK-NOT:   Cost for VF
; CHECK:       Cost for VF 32:
; CHECK-NOT:   Cost for VF
; CHECK:       Cost for VF vscale x 16:
; CHECK-NEXT:  LV: Selecting VF: vscale x 16.
;
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %x = load i8, ptr %p, align 1
  %y = sext i8 %x to i16
  %base = shl nuw nsw i64 %iv, 3
  %gep.in.0 = getelementptr inbounds nuw i16, ptr %in, i64 %base
  %l.0 = load i16, ptr %gep.in.0, align 2
  %gep.out.0 = getelementptr inbounds nuw i16, ptr %out, i64 %base
  %s.0 = add i16 %l.0, %y
  store i16 %s.0, ptr %gep.out.0, align 2
  %off.1 = or disjoint i64 %base, 1
  %gep.in.1 = getelementptr inbounds nuw i16, ptr %in, i64 %off.1
  %l.1 = load i16, ptr %gep.in.1, align 2
  %gep.out.1 = getelementptr inbounds nuw i16, ptr %out, i64 %off.1
  %s.1 = add i16 %l.1, %y
  store i16 %s.1, ptr %gep.out.1, align 2
  %off.2 = or disjoint i64 %base, 2
  %gep.in.2 = getelementptr inbounds nuw i16, ptr %in, i64 %off.2
  %l.2 = load i16, ptr %gep.in.2, align 2
  %gep.out.2 = getelementptr inbounds nuw i16, ptr %out, i64 %off.2
  %s.2 = add i16 %l.2, %y
  store i16 %s.2, ptr %gep.out.2, align 2
  %off.3 = or disjoint i64 %base, 3
  %gep.in.3 = getelementptr inbounds nuw i16, ptr %in, i64 %off.3
  %l.3 = load i16, ptr %gep.in.3, align 2
  %gep.out.3 = getelementptr inbounds nuw i16, ptr %out, i64 %off.3
  %s.3 = add i16 %l.3, %y
  store i16 %s.3, ptr %gep.out.3, align 2
  %off.4 = or disjoint i64 %base, 4
  %gep.in.4 = getelementptr inbounds nuw i16, ptr %in, i64 %off.4
  %l.4 = load i16, ptr %gep.in.4, align 2
  %gep.out.4 = getelementptr inbounds nuw i16, ptr %out, i64 %off.4
  %s.4 = add i16 %l.4, %y
  store i16 %s.4, ptr %gep.out.4, align 2
  %off.5 = or disjoint i64 %base, 5
  %gep.in.5 = getelementptr inbounds nuw i16, ptr %in, i64 %off.5
  %l.5 = load i16, ptr %gep.in.5, align 2
  %gep.out.5 = getelementptr inbounds nuw i16, ptr %out, i64 %off.5
  %s.5 = add i16 %l.5, %y
  store i16 %s.5, ptr %gep.out.5, align 2
  %off.6 = or disjoint i64 %base, 6
  %gep.in.6 = getelementptr inbounds nuw i16, ptr %in, i64 %off.6
  %l.6 = load i16, ptr %gep.in.6, align 2
  %gep.out.6 = getelementptr inbounds nuw i16, ptr %out, i64 %off.6
  %s.6 = add i16 %l.6, %y
  store i16 %s.6, ptr %gep.out.6, align 2
  %off.7 = or disjoint i64 %base, 7
  %gep.in.7 = getelementptr inbounds nuw i16, ptr %in, i64 %off.7
  %l.7 = load i16, ptr %gep.in.7, align 2
  %gep.out.7 = getelementptr inbounds nuw i16, ptr %out, i64 %off.7
  %s.7 = add i16 %l.7, %y
  store i16 %s.7, ptr %gep.out.7, align 2
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 64
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}
