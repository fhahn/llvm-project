; REQUIRES: asserts
; RUN: opt -p loop-vectorize -mtriple=armv8-- -mattr=+neon \
; RUN:     -enable-early-exit-vectorization-with-side-effects \
; RUN:     -force-target-supports-masked-memory-ops -disable-output \
; RUN:     -vplan-print-after=printOptimizedVPlan %s 2>&1 | FileCheck %s

; llvm.mask.beforefirst is only expanded for VF 2, so VF 2 needs its own VPlan.
define void @early_exit_with_store(ptr noalias dereferenceable(1024) %src, ptr noalias dereferenceable(1024) %dst) {
; CHECK-LABEL: VPlan for loop in 'early_exit_with_store' after printOptimizedVPlan@2
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={2},UF>=1' {
; CHECK:         EMIT vp<{{.+}}> = active lane mask
; CHECK-LABEL: VPlan for loop in 'early_exit_with_store' after printOptimizedVPlan@3
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={4,8,16},UF>=1' {
; CHECK:         WIDEN-INTRINSIC vp<{{.+}}> = call llvm.mask.beforefirst(
;
entry:
  br label %loop.header

loop.header:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop.latch ]
  %gep.dst = getelementptr i8, ptr %dst, i64 %iv
  store i8 0, ptr %gep.dst, align 1
  %gep.src = getelementptr i8, ptr %src, i64 %iv
  %l = load i8, ptr %gep.src, align 1
  %c = icmp eq i8 %l, 0
  br i1 %c, label %exit, label %loop.latch

loop.latch:
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 1024
  br i1 %ec, label %exit, label %loop.header

exit:
  ret void
}
