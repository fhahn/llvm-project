; RUN: opt -passes=loop-vectorize,slp-vectorizer -slp-use-vplan \
; RUN:   -force-vector-width=4 -force-vector-interleave=1 \
; RUN:   -vplan-print-after=printFinalVPlan,widenStores \
; RUN:   -mtriple=x86_64-unknown-linux-gnu -disable-output %s 2>&1 | FileCheck %s

define void @loop(ptr %p) {
entry:
  br label %loop
loop:
  %iv = phi i64 [ 0, %entry ], [ %iv.next, %loop ]
  %gep = getelementptr i32, ptr %p, i64 %iv
  store i32 0, ptr %gep
  %iv.next = add i64 %iv, 1
  %cmp = icmp ult i64 %iv.next, 8
  br i1 %cmp, label %loop, label %exit
exit:
  ret void
}

define void @constants(ptr %p) {
  %p1 = getelementptr inbounds i32, ptr %p, i64 1
  %p2 = getelementptr inbounds i32, ptr %p, i64 2
  %p3 = getelementptr inbounds i32, ptr %p, i64 3
  store i32 0, ptr %p, align 4
  store i32 1, ptr %p1, align 4
  store i32 2, ptr %p2, align 4
  store i32 3, ptr %p3, align 4
  ret void
}
