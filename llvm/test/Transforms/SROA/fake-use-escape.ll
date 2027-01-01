; RUN: opt -S -passes=sroa %s | FileCheck %s
;
;; Check that we do not assert. The fake_use instruction that uses the address of
;; bar is removed when promoting bar.addr.
;
; CHECK: define{{.*}}foo
; CHECK-NEXT: entry:
; CHECK-NEXT: ret void

define void @_Z3fooPi(ptr %bar) {
entry:
  %bar.addr = alloca ptr, align 8
  %baz = alloca ptr, align 8
  store ptr %bar, ptr %bar.addr, align 8
  store ptr %bar.addr, ptr %baz, align 8
  %0 = load ptr, ptr %bar.addr, align 8
  %1 = load ptr, ptr %baz, align 8
  call void (...) @llvm.fake.use(ptr %1)
  ret void
}

declare void @llvm.fake.use(...)
