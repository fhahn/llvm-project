; REQUIRES: asserts
; RUN: opt -passes='instcombine<no-verify-fixpoint;only-changed>,gvn,instcombine<no-verify-fixpoint;only-changed>' -disable-output -debug-only=instcombine %s 2>&1 | FileCheck --check-prefix=CHANGED %s
; RUN: opt -passes='instcombine<no-verify-fixpoint;only-changed>,instcombine<no-verify-fixpoint>' -disable-output -debug-only=instcombine %s 2>&1 | FileCheck --check-prefix=ALL %s
; RUN: opt -passes='instcombine<no-verify-fixpoint>,gvn,instcombine<no-verify-fixpoint;only-changed>' -disable-output -debug-only=instcombine %s 2>&1 | FileCheck --check-prefix=ALL %s
; RUN: opt -passes='instcombine<no-verify-fixpoint;only-changed>,instcombine<no-verify-fixpoint>,gvn,instcombine<no-verify-fixpoint;only-changed>' -disable-output -debug-only=instcombine %s 2>&1 | FileCheck --check-prefixes=ALL,THIRD %s
; RUN: opt -passes='instcombine<only-changed>,gvn,instcombine<only-changed>' -disable-output -debug-only=instcombine %s 2>&1 | FileCheck --check-prefix=ALL %s

; With only-changed, the second run only visits what GVN changed and instructions
; near that. Everything is visited without it, also if nothing changed since a run
; with it, if there is no earlier run with it to compare with, and if the run
; verifies the fixpoint.

declare void @use(i32)
declare void @use3(i32, i32, i32)
declare i32 @g(i32) nounwind willreturn memory(none)

; GVN replaces an operand of %sum. %far is not near the change.
define i32 @operand_changed(i32 %a, i32 %b) {
; CHANGED-LABEL: INSTCOMBINE ITERATION #1 on operand_changed
; CHANGED:       IC: Visiting: {{.*}}%far = mul
; CHANGED-LABEL: INSTCOMBINE ITERATION #1 on operand_changed
; CHANGED-NOT:   %far
; CHANGED:       IC: Visiting: {{.*}}%x = call
; CHANGED-NOT:   %far
; CHANGED:       IC: Visiting: {{.*}}%sum = add i32 %x, %x
; CHANGED-NOT:   %far
;
; ALL-LABEL:     INSTCOMBINE ITERATION #1 on operand_changed
; ALL:           IC: Visiting: {{.*}}%far = mul
; ALL-LABEL:     INSTCOMBINE ITERATION #1 on operand_changed
; ALL:           IC: Visiting: {{.*}}%far = mul
;
; THIRD-LABEL:   INSTCOMBINE ITERATION #1 on operand_changed
; THIRD:         IC: Visiting: {{.*}}%far = mul
  %far = mul i32 %a, %b
  call void @use(i32 %far)
  %x = call i32 @g(i32 %a)
  call void @use3(i32 %x, i32 %x, i32 %x)
  %y = call i32 @g(i32 %a)
  %sum = add i32 %x, %y
  ret i32 %sum
}
