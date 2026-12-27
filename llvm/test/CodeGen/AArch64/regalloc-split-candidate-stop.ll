; REQUIRES: asserts
; RUN: llc < %s -mtriple=aarch64-- -debug-only=regalloc -o /dev/null 2>&1 | FileCheck %s

; d0 to d30 are clobbered in both loops, d31 only in the first one. Growing the
; region for d0 stops, as it cannot be cheaper than isolating all blocks. d1 to
; d30 have the same interference and are skipped. d31 is used, with only the
; bundle of the first loop on the stack.

; CHECK:      $d0	static = 0, too expensive.
; CHECK-NEXT: $d1	static = 0, same interference as $d0
; CHECK:      $d30	static = 0, same interference as $d0
; CHECK-NEXT: $d31	static = 0, v=4, total = 2.0 with bundles EB#2.
; CHECK-NEXT: Split for $d31 in 1 bundles

define preserve_nonecc void @stop_growing_region(ptr %p, i1 %c.0, i1 %c.1, i1 %c.2, i1 %c.3) nounwind {
entry:
  %v = load volatile double, ptr %p
  br i1 %c.0, label %clobber.all, label %use

clobber.all:
  call void asm sideeffect "", "~{v0},~{v1},~{v2},~{v3},~{v4},~{v5},~{v6},~{v7},~{v8},~{v9},~{v10},~{v11},~{v12},~{v13},~{v14},~{v15},~{v16},~{v17},~{v18},~{v19},~{v20},~{v21},~{v22},~{v23},~{v24},~{v25},~{v26},~{v27},~{v28},~{v29},~{v30},~{v31}"()
  br i1 %c.1, label %clobber.all, label %use

use:
  store volatile double %v, ptr %p
  br i1 %c.2, label %clobber.most, label %exit

clobber.most:
  call void asm sideeffect "", "~{v0},~{v1},~{v2},~{v3},~{v4},~{v5},~{v6},~{v7},~{v8},~{v9},~{v10},~{v11},~{v12},~{v13},~{v14},~{v15},~{v16},~{v17},~{v18},~{v19},~{v20},~{v21},~{v22},~{v23},~{v24},~{v25},~{v26},~{v27},~{v28},~{v29},~{v30}"()
  br i1 %c.3, label %clobber.most, label %exit

exit:
  store volatile double %v, ptr %p
  ret void
}
