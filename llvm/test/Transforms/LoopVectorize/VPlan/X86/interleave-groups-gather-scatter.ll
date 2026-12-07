; RUN: opt -passes=loop-vectorize -force-vector-width=4 -force-vector-interleave=1 \
; RUN:     -enable-masked-interleaved-mem-accesses -mtriple=x86_64-- -disable-output \
; RUN:     -vplan-print-after=createInterleaveGroups %s 2>&1 | FileCheck %s
; REQUIRES: asserts

@src = global [4095 x i64] zeroinitializer, align 8

; The cost model chooses gathers and scatters for both interleave groups. The
; load of the last member may access @src out of bounds and is masked.
define void @load_group_with_masked_member(ptr noalias %dst, ptr noalias %c) #0 {
; CHECK-LABEL: VPlan for loop in 'load_group_with_masked_member' after VPlanTransforms::createInterleaveGroups{{$}}
; CHECK:         WIDEN ir<%l.0> = load ir<%gep.src.0>, align 8
; CHECK:         WIDEN ir<%l.1> = load ir<%gep.src.1>, align 8
; CHECK:         WIDEN ir<%l.2> = load ir<%gep.src.2>, align 8
; CHECK:         WIDEN ir<%l.3> = load ir<%gep.src.3>, ir<%cmp>, align 8
; CHECK:         WIDEN store ir<%gep.dst.0>, ir<%p.0>, align 8
; CHECK:         WIDEN store ir<%gep.dst.1>, ir<%p.1>, align 8
; CHECK:         WIDEN store ir<%gep.dst.2>, ir<%p.2>, align 8
; CHECK:         WIDEN store ir<%gep.dst.3>, ir<%p.3>, align 8
; CHECK-NOT:     INTERLEAVE-GROUP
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

attributes #0 = { "min-legal-vector-width"="0" "target-cpu"="skylake-avx512" }
