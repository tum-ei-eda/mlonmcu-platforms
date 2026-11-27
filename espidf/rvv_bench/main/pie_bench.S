#include "pie_config.h"

/* IRAM, aligned input/output buffers, zero address post-increments.
 * ESP-IDF manages first-use and task context. All setup/capture is outside
 * timing. Multi-instruction cases report cycles per sequence, not per insn.
 */
.section .iram1,"ax",@progbits
.balign 16

.macro nop_case
.endm
.macro seq_load_add
    esp.vld.128.ip q2, a0, 0
    esp.vadd.s16 q2, q2, q1
.endm
.macro seq_mul_add
    esp.vmul.s16 q2, q0, q1
    esp.vadd.s16 q2, q2, q1
.endm
.macro seq_mul_mul
    esp.vmul.s16 q2, q0, q1
    esp.vmul.s16 q2, q2, q1
.endm
.macro seq_mac_mov
    esp.vmulas.s16.qacc q0, q1
    esp.srcmb.s16.qacc q2, a3, 0
.endm
.macro seq_qr_ar_qr
    esp.movi.32.a q0, a3, 0
    esp.movi.32.q q2, a3, 0
.endm

.macro pie_setup sar
    esp.vld.128.ip q0, a0, 0
    esp.vld.128.ip q1, a1, 0
    esp.orq q2, q0, q0
    esp.zero.qacc
    esp.zero.xacc
    li a3, \sar
    esp.movx.w.sar a3
.endm

.macro pie_case name, capture, sar, code:vararg
    .global pie_check_\name
    .type pie_check_\name, @function
pie_check_\name:
    pie_setup \sar
    \code
    .if (\capture == 3) || (\capture == 4)
        esp.st.qacc.l.l.128.ip a2, 16
        esp.st.qacc.l.h.128.ip a2, 16
        esp.st.qacc.h.l.128.ip a2, 16
        esp.st.qacc.h.h.128.ip a2, 16
    .elseif \capture == 2
        esp.movx.r.xacc.l a3
        esp.movx.r.xacc.h a4
        sw a3, 0(a2)
        sw a4, 4(a2)
    .elseif \capture != 0
        esp.vst.128.ip q2, a2, 0
    .endif
    ret
    .size pie_check_\name, .-pie_check_\name

    .balign 16
    .global pie_bench_\name
    .type pie_bench_\name, @function
pie_bench_\name:
    pie_setup \sar
    .rept PIE_WARMUP
        \code
    .endr
    li t0, PIE_LOOPS
    csrr t1, mcycle
1:
    .rept PIE_UNROLL
        \code
    .endr
    addi t0, t0, -1
    bnez t0, 1b
    csrr a0, mcycle
    sub a0, a0, t1
    ret
    .size pie_bench_\name, .-pie_bench_\name
.endm

#define PIE_CASE(ID, OP, GROUP, LABEL, CAPTURE, SAR, ...) pie_case ID, CAPTURE, SAR, __VA_ARGS__
#include "pie_cases.def"
#undef PIE_CASE
