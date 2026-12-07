; RUN: opt -p loop-vectorize -mtriple=riscv64 -mattr=+v -tail-folding-policy=dont-fold-tail \
; RUN:     -pass-remarks=loop-vectorize -pass-remarks-analysis=loop-vectorize \
; RUN:     -disable-output %s 2>&1 | FileCheck --implicit-check-not="invalid costs" %s

; The loop is vectorized with strided stores. The invalid cost of the interleave
; group of the stores does not prevent vectorization at VF vscale x 8.
define void @store_group_with_invalid_cost(ptr noalias %dst, ptr noalias %src, i64 %n) {
; CHECK: remark: <unknown>:0:0: vectorized loop (vectorization width: vscale x 8, interleaved count: 1)
entry:
  br label %loop

loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %gep.src = getelementptr inbounds i16, ptr %src, i64 %iv
  %l = load i16, ptr %gep.src, align 2
  %gep.0 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 0
  store i16 %l, ptr %gep.0, align 2
  %gep.1 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 1
  store i16 %l, ptr %gep.1, align 2
  %gep.2 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 2
  store i16 %l, ptr %gep.2, align 2
  %gep.3 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 3
  store i16 %l, ptr %gep.3, align 2
  %gep.4 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 4
  store i16 %l, ptr %gep.4, align 2
  %gep.5 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 5
  store i16 %l, ptr %gep.5, align 2
  %gep.6 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 6
  store i16 %l, ptr %gep.6, align 2
  %gep.7 = getelementptr inbounds [8 x i16], ptr %dst, i64 %iv, i64 7
  store i16 %l, ptr %gep.7, align 2
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, %n
  br i1 %ec, label %exit, label %loop

exit:
  ret void
}
