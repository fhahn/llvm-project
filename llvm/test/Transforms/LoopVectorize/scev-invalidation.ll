; RUN: opt < %s -passes="require<scalar-evolution>,print<scalar-evolution>,loop-vectorize" --verify-scev -force-vector-interleave=2 -force-vector-width=8 -S | FileCheck %s

; CHECK-LABEL: @main(
; CHECK: vector.body
define i32 @main(i32 %.pre) {
entry:
  br label %for.body

for.body:
  %g.019 = phi i16 [ 0, %entry ], [ %dec7, %for.body ]
  %and = and i32 %.pre, 40
  %0 = sub i32 0, %and
  %dec7 = add i16 %g.019, 1
  %cmp.not = icmp eq i16 %dec7, 0
  br i1 %cmp.not, label %for.inc16, label %for.body

for.inc16:
  %1 = phi i32 [ %inc, %for.inc16 ], [ 0, %for.body ]
  %inc = add i32 %1, 1
  %add12 = add i32 %0, %1
  br label %for.inc16
}

; Make sure the exit counts of %middle.header and %outer.header are invalidated
; after vectorizing %inner.header, whose early exit also leaves both.
; CHECK-LABEL: @early_exit_leaves_parent_loops(
; CHECK: vector.body
define void @early_exit_leaves_parent_loops(i64 %n) {
entry:
  br label %outer.header

outer.header:
  %outer.iv = phi i64 [ 0, %entry ], [ %outer.iv.next, %outer.latch ]
  br label %middle.header

middle.header:
  %middle.iv = phi i64 [ 0, %outer.header ], [ %middle.iv.next, %middle.latch ]
  br label %inner.header

inner.header:
  %iv = phi i64 [ 0, %middle.header ], [ %iv.next, %inner.latch ]
  %c = icmp eq i64 %outer.iv, 3
  br i1 %c, label %exit, label %inner.latch

inner.latch:
  %iv.next = add nuw nsw i64 %iv, 1
  %ec = icmp eq i64 %iv.next, 64
  br i1 %ec, label %middle.latch, label %inner.header

middle.latch:
  %middle.iv.next = add nuw nsw i64 %middle.iv, 1
  %middle.ec = icmp eq i64 %middle.iv.next, %n
  br i1 %middle.ec, label %outer.latch, label %middle.header

outer.latch:
  %outer.iv.next = add nuw nsw i64 %outer.iv, 1
  %outer.ec = icmp eq i64 %outer.iv.next, %n
  br i1 %outer.ec, label %exit, label %outer.header

exit:
  ret void
}
