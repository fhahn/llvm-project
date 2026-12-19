; RUN: opt -force-partial-aliasing-vectorization -force-target-supports-masked-memory-ops \
; RUN:   -tail-folding-policy=must-fold-tail -force-vector-width=4 -force-vector-interleave=2 \
; RUN:   -passes=loop-vectorize -pass-remarks-missed=loop-vectorize -disable-output %s 2>&1 | FileCheck --check-prefix=VF4 %s
; RUN: opt -force-partial-aliasing-vectorization -force-target-supports-masked-memory-ops \
; RUN:   -tail-folding-policy=must-fold-tail -force-vector-width=1 -force-vector-interleave=2 \
; RUN:   -passes=loop-vectorize -pass-remarks-missed=loop-vectorize -disable-output %s 2>&1 | FileCheck --check-prefix=VF1 %s

; The VF=1 plan is alias-masked as well, so interleaving is disabled.
; VF1: remark: {{.*}} vectorization is not possible
; VF1-NEXT: remark: {{.*}} Unable to interleave due to partial aliasing vectorization.
define void @alias_mask(ptr noalias %a, ptr %b, ptr %c, i64 %n) {
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %gep.a = getelementptr inbounds i8, ptr %a, i64 %iv
  %l.a = load i8, ptr %gep.a, align 1
  %gep.b = getelementptr inbounds i8, ptr %b, i64 %iv
  %l.b = load i8, ptr %gep.b, align 1
  %add = add i8 %l.b, %l.a
  %gep.c = getelementptr inbounds i8, ptr %c, i64 %iv
  store i8 %add, ptr %gep.c, align 1
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, %n
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}

; Alias-masking is enabled by the cost model, but no VPlan is built (the
; replicated maxnum reduction has an invalid cost), so there is no alias-masked
; plan to blame for not interleaving.
; VF4-NOT: partial aliasing
; VF4: remark: {{.*}} vectorization is not possible
; VF4-NEXT: remark: {{.*}} Ignoring UserIC, because interleaving was avoided up front
; VF4-NOT: remark
define float @no_plan(ptr %a, ptr %b, i64 %n) {
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %max = phi float [ 0.0, %entry ], [ %max.next, %loop ]
  %gep.a = getelementptr inbounds float, ptr %a, i64 %iv
  %l = load float, ptr %gep.a, align 4
  %max.next = call float @llvm.maxnum.f32(float %max, float %l)
  %gep.b = getelementptr inbounds float, ptr %b, i64 %iv
  store float %l, ptr %gep.b, align 4
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, %n
  br i1 %ec, label %exit, label %loop

exit:
  ret float %max.next
}
