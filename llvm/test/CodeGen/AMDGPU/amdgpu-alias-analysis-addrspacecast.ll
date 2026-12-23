; RUN: opt -mtriple=amdgpu-- -passes=aa-eval -aa-pipeline=basic-aa,amdgpu-aa -print-all-alias-modref-info -disable-output < %s 2>&1 | FileCheck %s

; Only the address space of %p1 shows that %gep cannot alias %p.
; CHECK-LABEL: Function: test_gep_of_global_vs_local
; CHECK: NoAlias:	i8* %gep, i8 addrspace(3)* %p
define void @test_gep_of_global_vs_local(ptr addrspace(3) %p, ptr addrspace(1) %p1, i64 %i) {
  %cast = addrspacecast ptr addrspace(1) %p1 to ptr
  %gep = getelementptr i8, ptr %cast, i64 %i
  load i8, ptr addrspace(3) %p
  load i8, ptr %gep
  ret void
}
