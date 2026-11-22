; RUN: llc -mtriple=arm64-apple-macosx -mcpu=apple-m1 -O3 < %s | FileCheck %s --check-prefix=OFF
; RUN: llc -mtriple=arm64-apple-macosx -mcpu=apple-m1 -O3 -misched-early-pressure < %s | FileCheck %s --check-prefix=ON

; 24 independent expression trees, each ending in a store, with all trees
; computed before the first store in source order. The region starts far above
; the FPR pressure limit. By default, the bottom-up scheduler schedules the
; stores first (node order) and interleaves the trees, which causes spills.
; With -misched-early-pressure, started subtrees are completed first and the
; trees are scheduled one after another without spilling.

; OFF-LABEL: trees:
; OFF:         8-byte Spill
; OFF:         8-byte Reload
; OFF:         ret

; ON-LABEL: trees:
; ON-NOT:      Spill
; ON-NOT:      Reload
; ON-NOT:      [sp
; ON:          ret

define void @trees(ptr noalias %src, ptr noalias %dst, double %s0, double %s1) {
entry:
  %p0 = getelementptr inbounds double, ptr %src, i64 0
  %l0 = load double, ptr %p0, align 8
  %p1 = getelementptr inbounds double, ptr %src, i64 1
  %l1 = load double, ptr %p1, align 8
  %p2 = getelementptr inbounds double, ptr %src, i64 2
  %l2 = load double, ptr %p2, align 8
  %p3 = getelementptr inbounds double, ptr %src, i64 3
  %l3 = load double, ptr %p3, align 8
  %p4 = getelementptr inbounds double, ptr %src, i64 4
  %l4 = load double, ptr %p4, align 8
  %p5 = getelementptr inbounds double, ptr %src, i64 5
  %l5 = load double, ptr %p5, align 8
  %p6 = getelementptr inbounds double, ptr %src, i64 6
  %l6 = load double, ptr %p6, align 8
  %p7 = getelementptr inbounds double, ptr %src, i64 7
  %l7 = load double, ptr %p7, align 8
  %p8 = getelementptr inbounds double, ptr %src, i64 8
  %l8 = load double, ptr %p8, align 8
  %p9 = getelementptr inbounds double, ptr %src, i64 9
  %l9 = load double, ptr %p9, align 8
  %p10 = getelementptr inbounds double, ptr %src, i64 10
  %l10 = load double, ptr %p10, align 8
  %p11 = getelementptr inbounds double, ptr %src, i64 11
  %l11 = load double, ptr %p11, align 8
  %p12 = getelementptr inbounds double, ptr %src, i64 12
  %l12 = load double, ptr %p12, align 8
  %p13 = getelementptr inbounds double, ptr %src, i64 13
  %l13 = load double, ptr %p13, align 8
  %p14 = getelementptr inbounds double, ptr %src, i64 14
  %l14 = load double, ptr %p14, align 8
  %p15 = getelementptr inbounds double, ptr %src, i64 15
  %l15 = load double, ptr %p15, align 8
  %p16 = getelementptr inbounds double, ptr %src, i64 16
  %l16 = load double, ptr %p16, align 8
  %p17 = getelementptr inbounds double, ptr %src, i64 17
  %l17 = load double, ptr %p17, align 8
  %p18 = getelementptr inbounds double, ptr %src, i64 18
  %l18 = load double, ptr %p18, align 8
  %p19 = getelementptr inbounds double, ptr %src, i64 19
  %l19 = load double, ptr %p19, align 8
  %p20 = getelementptr inbounds double, ptr %src, i64 20
  %l20 = load double, ptr %p20, align 8
  %p21 = getelementptr inbounds double, ptr %src, i64 21
  %l21 = load double, ptr %p21, align 8
  %p22 = getelementptr inbounds double, ptr %src, i64 22
  %l22 = load double, ptr %p22, align 8
  %p23 = getelementptr inbounds double, ptr %src, i64 23
  %l23 = load double, ptr %p23, align 8
  %p24 = getelementptr inbounds double, ptr %src, i64 24
  %l24 = load double, ptr %p24, align 8
  %p25 = getelementptr inbounds double, ptr %src, i64 25
  %l25 = load double, ptr %p25, align 8
  %p26 = getelementptr inbounds double, ptr %src, i64 26
  %l26 = load double, ptr %p26, align 8
  %p27 = getelementptr inbounds double, ptr %src, i64 27
  %l27 = load double, ptr %p27, align 8
  %p28 = getelementptr inbounds double, ptr %src, i64 28
  %l28 = load double, ptr %p28, align 8
  %p29 = getelementptr inbounds double, ptr %src, i64 29
  %l29 = load double, ptr %p29, align 8
  %p30 = getelementptr inbounds double, ptr %src, i64 30
  %l30 = load double, ptr %p30, align 8
  %p31 = getelementptr inbounds double, ptr %src, i64 31
  %l31 = load double, ptr %p31, align 8
  %p32 = getelementptr inbounds double, ptr %src, i64 32
  %l32 = load double, ptr %p32, align 8
  %p33 = getelementptr inbounds double, ptr %src, i64 33
  %l33 = load double, ptr %p33, align 8
  %p34 = getelementptr inbounds double, ptr %src, i64 34
  %l34 = load double, ptr %p34, align 8
  %p35 = getelementptr inbounds double, ptr %src, i64 35
  %l35 = load double, ptr %p35, align 8
  %p36 = getelementptr inbounds double, ptr %src, i64 36
  %l36 = load double, ptr %p36, align 8
  %p37 = getelementptr inbounds double, ptr %src, i64 37
  %l37 = load double, ptr %p37, align 8
  %p38 = getelementptr inbounds double, ptr %src, i64 38
  %l38 = load double, ptr %p38, align 8
  %p39 = getelementptr inbounds double, ptr %src, i64 39
  %l39 = load double, ptr %p39, align 8
  %p40 = getelementptr inbounds double, ptr %src, i64 40
  %l40 = load double, ptr %p40, align 8
  %p41 = getelementptr inbounds double, ptr %src, i64 41
  %l41 = load double, ptr %p41, align 8
  %p42 = getelementptr inbounds double, ptr %src, i64 42
  %l42 = load double, ptr %p42, align 8
  %p43 = getelementptr inbounds double, ptr %src, i64 43
  %l43 = load double, ptr %p43, align 8
  %p44 = getelementptr inbounds double, ptr %src, i64 44
  %l44 = load double, ptr %p44, align 8
  %p45 = getelementptr inbounds double, ptr %src, i64 45
  %l45 = load double, ptr %p45, align 8
  %p46 = getelementptr inbounds double, ptr %src, i64 46
  %l46 = load double, ptr %p46, align 8
  %p47 = getelementptr inbounds double, ptr %src, i64 47
  %l47 = load double, ptr %p47, align 8
  %x0 = fmul double %l0, %s0
  %y0 = fmul double %l1, %s1
  %z0 = fadd double %x0, %y0
  %w0 = fmul double %z0, %l0
  %x1 = fmul double %l2, %s0
  %y1 = fmul double %l3, %s1
  %z1 = fadd double %x1, %y1
  %w1 = fmul double %z1, %l2
  %x2 = fmul double %l4, %s0
  %y2 = fmul double %l5, %s1
  %z2 = fadd double %x2, %y2
  %w2 = fmul double %z2, %l4
  %x3 = fmul double %l6, %s0
  %y3 = fmul double %l7, %s1
  %z3 = fadd double %x3, %y3
  %w3 = fmul double %z3, %l6
  %x4 = fmul double %l8, %s0
  %y4 = fmul double %l9, %s1
  %z4 = fadd double %x4, %y4
  %w4 = fmul double %z4, %l8
  %x5 = fmul double %l10, %s0
  %y5 = fmul double %l11, %s1
  %z5 = fadd double %x5, %y5
  %w5 = fmul double %z5, %l10
  %x6 = fmul double %l12, %s0
  %y6 = fmul double %l13, %s1
  %z6 = fadd double %x6, %y6
  %w6 = fmul double %z6, %l12
  %x7 = fmul double %l14, %s0
  %y7 = fmul double %l15, %s1
  %z7 = fadd double %x7, %y7
  %w7 = fmul double %z7, %l14
  %x8 = fmul double %l16, %s0
  %y8 = fmul double %l17, %s1
  %z8 = fadd double %x8, %y8
  %w8 = fmul double %z8, %l16
  %x9 = fmul double %l18, %s0
  %y9 = fmul double %l19, %s1
  %z9 = fadd double %x9, %y9
  %w9 = fmul double %z9, %l18
  %x10 = fmul double %l20, %s0
  %y10 = fmul double %l21, %s1
  %z10 = fadd double %x10, %y10
  %w10 = fmul double %z10, %l20
  %x11 = fmul double %l22, %s0
  %y11 = fmul double %l23, %s1
  %z11 = fadd double %x11, %y11
  %w11 = fmul double %z11, %l22
  %x12 = fmul double %l24, %s0
  %y12 = fmul double %l25, %s1
  %z12 = fadd double %x12, %y12
  %w12 = fmul double %z12, %l24
  %x13 = fmul double %l26, %s0
  %y13 = fmul double %l27, %s1
  %z13 = fadd double %x13, %y13
  %w13 = fmul double %z13, %l26
  %x14 = fmul double %l28, %s0
  %y14 = fmul double %l29, %s1
  %z14 = fadd double %x14, %y14
  %w14 = fmul double %z14, %l28
  %x15 = fmul double %l30, %s0
  %y15 = fmul double %l31, %s1
  %z15 = fadd double %x15, %y15
  %w15 = fmul double %z15, %l30
  %x16 = fmul double %l32, %s0
  %y16 = fmul double %l33, %s1
  %z16 = fadd double %x16, %y16
  %w16 = fmul double %z16, %l32
  %x17 = fmul double %l34, %s0
  %y17 = fmul double %l35, %s1
  %z17 = fadd double %x17, %y17
  %w17 = fmul double %z17, %l34
  %x18 = fmul double %l36, %s0
  %y18 = fmul double %l37, %s1
  %z18 = fadd double %x18, %y18
  %w18 = fmul double %z18, %l36
  %x19 = fmul double %l38, %s0
  %y19 = fmul double %l39, %s1
  %z19 = fadd double %x19, %y19
  %w19 = fmul double %z19, %l38
  %x20 = fmul double %l40, %s0
  %y20 = fmul double %l41, %s1
  %z20 = fadd double %x20, %y20
  %w20 = fmul double %z20, %l40
  %x21 = fmul double %l42, %s0
  %y21 = fmul double %l43, %s1
  %z21 = fadd double %x21, %y21
  %w21 = fmul double %z21, %l42
  %x22 = fmul double %l44, %s0
  %y22 = fmul double %l45, %s1
  %z22 = fadd double %x22, %y22
  %w22 = fmul double %z22, %l44
  %x23 = fmul double %l46, %s0
  %y23 = fmul double %l47, %s1
  %z23 = fadd double %x23, %y23
  %w23 = fmul double %z23, %l46
  %q0 = getelementptr inbounds double, ptr %dst, i64 0
  store double %w0, ptr %q0, align 8
  %q1 = getelementptr inbounds double, ptr %dst, i64 1
  store double %w1, ptr %q1, align 8
  %q2 = getelementptr inbounds double, ptr %dst, i64 2
  store double %w2, ptr %q2, align 8
  %q3 = getelementptr inbounds double, ptr %dst, i64 3
  store double %w3, ptr %q3, align 8
  %q4 = getelementptr inbounds double, ptr %dst, i64 4
  store double %w4, ptr %q4, align 8
  %q5 = getelementptr inbounds double, ptr %dst, i64 5
  store double %w5, ptr %q5, align 8
  %q6 = getelementptr inbounds double, ptr %dst, i64 6
  store double %w6, ptr %q6, align 8
  %q7 = getelementptr inbounds double, ptr %dst, i64 7
  store double %w7, ptr %q7, align 8
  %q8 = getelementptr inbounds double, ptr %dst, i64 8
  store double %w8, ptr %q8, align 8
  %q9 = getelementptr inbounds double, ptr %dst, i64 9
  store double %w9, ptr %q9, align 8
  %q10 = getelementptr inbounds double, ptr %dst, i64 10
  store double %w10, ptr %q10, align 8
  %q11 = getelementptr inbounds double, ptr %dst, i64 11
  store double %w11, ptr %q11, align 8
  %q12 = getelementptr inbounds double, ptr %dst, i64 12
  store double %w12, ptr %q12, align 8
  %q13 = getelementptr inbounds double, ptr %dst, i64 13
  store double %w13, ptr %q13, align 8
  %q14 = getelementptr inbounds double, ptr %dst, i64 14
  store double %w14, ptr %q14, align 8
  %q15 = getelementptr inbounds double, ptr %dst, i64 15
  store double %w15, ptr %q15, align 8
  %q16 = getelementptr inbounds double, ptr %dst, i64 16
  store double %w16, ptr %q16, align 8
  %q17 = getelementptr inbounds double, ptr %dst, i64 17
  store double %w17, ptr %q17, align 8
  %q18 = getelementptr inbounds double, ptr %dst, i64 18
  store double %w18, ptr %q18, align 8
  %q19 = getelementptr inbounds double, ptr %dst, i64 19
  store double %w19, ptr %q19, align 8
  %q20 = getelementptr inbounds double, ptr %dst, i64 20
  store double %w20, ptr %q20, align 8
  %q21 = getelementptr inbounds double, ptr %dst, i64 21
  store double %w21, ptr %q21, align 8
  %q22 = getelementptr inbounds double, ptr %dst, i64 22
  store double %w22, ptr %q22, align 8
  %q23 = getelementptr inbounds double, ptr %dst, i64 23
  store double %w23, ptr %q23, align 8
  ret void
}
