; RUN: opt -passes=constraint-elimination -S -debug %s 2>&1 | FileCheck %s

; REQUIRES: asserts

define i1 @test_and_ule(i4 %x, i4 %y, i4 %z) {
; CHECK:      Processing fact to add to the system: icmp ule i4 %x, %y
; CHECK-NEXT: Adding 'icmp ule i4 %x, %y'
; CHECK-NEXT:  constraint: %x + -1 * %y <= 0

; CHECK:      Processing fact to add to the system: icmp ule i4 %y, %z
; CHECK-NEXT: Adding 'icmp ule i4 %y, %z'
; CHECK-NEXT:  constraint: %y + -1 * %z <= 0

; CHECK: Checking   %t.1 = icmp ule i4 %x, %z
; CHECK: Condition icmp ule i4 %x, %z implied by dominating constraints

; CHECK: Removing %y + -1 * %z <= 0
; CHECK: Removing %x + -1 * %y <= 0

entry:
  %c.1 = icmp ule i4 %x, %y
  %c.2 = icmp ule i4 %y, %z
  %and = and i1 %c.1, %c.2
  br i1 %and, label %bb1, label %exit

bb1:
  %t.1 = icmp ule i4 %x, %z
  ret i1 %t.1

exit:
  %c.3 = icmp ule i4 %x, %z
  ret i1 %c.3
}

define i1 @test_and_ugt(i4 %x, i4 %y, i4 %z) {
; CHECK:      Processing fact to add to the system: icmp ugt i4 %x, %y
; CHECK-NEXT: Adding 'icmp ugt i4 %x, %y'
; CHECK-NEXT:  constraint: -1 * %x + %y <= -1

; CHECK:      Processing fact to add to the system: icmp ugt i4 %y, %z
; CHECK-NEXT: Adding 'icmp ugt i4 %y, %z'
; CHECK-NEXT:  constraint: -1 * %y + %z <= -1

; CHECK: Checking   %f.1 = icmp ule i4 %x, %z
; CHECK: Condition icmp ugt i4 %x, %z implied by dominating constraints

; CHECK: Removing -1 * %y + %z <= -1
; CHECK: Removing -1 * %x + %y <= -1

entry:
  %c.1 = icmp ugt i4 %x, %y
  %c.2 = icmp ugt i4 %y, %z
  %and = and i1 %c.1, %c.2
  br i1 %and, label %bb1, label %exit

bb1:
  %f.1 = icmp ule i4 %x, %z
  ret i1 %f.1

exit:
  %c.3 = icmp ule i4 %x, %z
  ret i1 %c.3
}

; Rows assumed temporarily to check an implied disjunct are removed again.
define void @test_and_implied_disjunct(i4 %x, i4 %y) {
; CHECK:      Processing implied fact to add to the system: icmp uge i4 %x, 5
; CHECK-NEXT: Assuming temporarily: icmp uge i4 %x, %y
; CHECK-NEXT: Adding 'icmp uge i4 %x, %y'
; CHECK-NEXT:  constraint: -1 * %x + %y <= 0
; CHECK-NOT:  Adding 'icmp uge i4 %x, 5'

; CHECK:      Processing implied fact to add to the system: icmp uge i4 %x, %y
; CHECK-NEXT: Assuming temporarily: icmp uge i4 %x, 5
; CHECK-NEXT: Adding 'icmp uge i4 %x, 5'
; CHECK-NEXT:  constraint: -1 * %x <= -5
; CHECK:      Adding 'icmp uge i4 %x, %y'
; CHECK-NEXT:  constraint: -1 * %x + %y <= 0

; CHECK: Checking   %t.0 = icmp uge i4 %x, %y
; CHECK: Condition icmp uge i4 %x, %y implied by dominating constraints

entry:
  %y.ule = icmp ule i4 %y, 5
  call void @llvm.assume(i1 %y.ule)
  %c.0 = icmp ult i4 %x, 5
  %c.1 = icmp ult i4 %x, %y
  %and = select i1 %c.0, i1 %c.1, i1 false
  br i1 %and, label %then, label %else

then:
  ret void

else:
  %t.0 = icmp uge i4 %x, %y
  call void @use(i1 %t.0)
  ret void
}

declare void @use(i1)
