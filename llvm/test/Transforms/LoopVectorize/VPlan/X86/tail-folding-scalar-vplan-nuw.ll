; RUN: opt -passes=loop-vectorize -tail-folding-policy=prefer-fold-tail \
; RUN:     -mtriple=x86_64-- -disable-output \
; RUN:     -vplan-print-before=hoistPredicatedLoads %s 2>&1 | FileCheck %s

; REQUIRES: asserts

; The canonical IV increment of the tail-folded loop may overflow for vector
; VFs, but not for VF 1, so the VPlan for VF 1 keeps NUW.
define void @canonical_iv_nuw_scalar_vplan(ptr %dst) {
; CHECK-LABEL: VPlan for loop in 'canonical_iv_nuw_scalar_vplan' before VPlanTransforms::hoistPredicatedLoads
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={1},UF>=1' {
; CHECK:         EMIT vp<%index.next> = add nuw vp<{{.+}}>, vp<{{.+}}>
; CHECK-LABEL: VPlan for loop in 'canonical_iv_nuw_scalar_vplan' before VPlanTransforms::hoistPredicatedLoads@2
; CHECK-NEXT:  VPlan 'Initial VPlan for VF={2,4},UF>=1' {
; CHECK:         EMIT vp<%index.next> = add vp<{{.+}}>, vp<{{.+}}>
;
entry:
  br label %loop

loop:
  %iv = phi i32 [ 0, %entry ], [ %iv.next, %loop ]
  %gep = getelementptr inbounds i32, ptr %dst, i32 %iv
  store i32 %iv, ptr %gep, align 4
  %iv.next = add nuw i32 %iv, 1
  %ec = icmp eq i32 %iv.next, -6
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}
