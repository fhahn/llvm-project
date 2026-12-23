; RUN: opt -passes=sroa -S %s -o - | FileCheck %s --implicit-check-not="#dbg_"

;; Check that the value of a dbg.assign is replaced by the stored value. The
;; dbg.assign is used for the first store with its DIAssignID.

; CHECK-LABEL: define void @shared_assign_id(
; CHECK-NEXT: #dbg_value(i32 %x, ![[E:[0-9]+]], !DIExpression(),
; CHECK-NEXT: call void @g()
; CHECK-NEXT: #dbg_value(i32 %y, ![[E]], !DIExpression(),
; CHECK-NEXT: ret void

; CHECK: ![[E]] = !DILocalVariable(name: "e",

define void @shared_assign_id(i32 %x, i32 %y) !dbg !5 {
  %e = alloca i32, align 4, !DIAssignID !10
    #dbg_assign(i1 poison, !9, !DIExpression(), !10, ptr %e, !DIExpression(), !12)
  store i32 %x, ptr %e, align 4, !DIAssignID !11
    #dbg_assign(i1 poison, !9, !DIExpression(), !11, ptr %e, !DIExpression(), !12)
  call void @g()
  store i32 %y, ptr %e, align 4, !DIAssignID !11
  ret void
}

declare void @g()

!llvm.dbg.cu = !{!0}
!llvm.module.flags = !{!3, !4}

!0 = distinct !DICompileUnit(language: DW_LANG_C11, file: !1, isOptimized: true, runtimeVersion: 0, emissionKind: FullDebug, enums: !2)
!1 = !DIFile(filename: "test.c", directory: "/")
!2 = !{}
!3 = !{i32 2, !"Debug Info Version", i32 3}
!4 = !{i32 7, !"debug-info-assignment-tracking", i1 true}
!5 = distinct !DISubprogram(name: "shared_assign_id", scope: !1, file: !1, line: 6, type: !6, scopeLine: 6, spFlags: DISPFlagDefinition | DISPFlagOptimized, unit: !0, retainedNodes: !2)
!6 = !DISubroutineType(types: !7)
!7 = !{null, !8}
!8 = !DIBasicType(name: "int", size: 32, encoding: DW_ATE_signed)
!9 = !DILocalVariable(name: "e", scope: !5, file: !1, line: 7, type: !8)
!10 = distinct !DIAssignID()
!11 = distinct !DIAssignID()
!12 = !DILocation(line: 0, scope: !5)
