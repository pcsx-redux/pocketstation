/*
 * Flash-write SWI probe. The harness copies this to WRAM STUB_ADDR and points the IRQ vector's
 * literal (WRAM 0x38) at it, with the kernel's own IRQ entry stored in orig_entry. On the first IRQ it
 * runs the SWI calls below once, records each r0, then hands the IRQ to the kernel untouched.
 * Identical bytes run under every kernel, so a difference in flash is a difference in the SWIs.
 */
    .arm
    .equ    PARAM, 0x580           @ +4: 1 while running, 600Dh when done; +8..+16: results
    .equ    BUF_A, 0x5C0           @ two 128-byte source buffers
    .equ    BUF_B, 0x640           @ the private stack sits above it, 6C0h..740h
    .equ    F_BANK_FLG, 0x06000008
    .equ    F_BANK_VAL, 0x06000100

    .global _start
_start:
    @ Private stack: some kernels share one stack top between IRQ and SVC mode, and the SWI
    @ below would then push over this IRQ frame.
    str     sp, saved_sp
    mov     sp, #0x740
    stmfd   sp!, {r0-r3, r12, lr}
    mov     r3, #PARAM
    ldr     r0, [r3, #4]
    cmp     r0, #0
    bne     out
    mov     r0, #1
    str     r0, [r3, #4]

    @ SWI 10h with a physical sector number: 0x91 -> 0x08004880.
    mov     r0, #0x91
    mov     r1, #BUF_A
    swi     0x10
    mov     r3, #PARAM
    str     r0, [r3, #8]

    @ Map physical block 5 as virtual bank 0, every other block to bank 15, only block 5 enabled.
    ldr     r2, =F_BANK_VAL
    mov     r0, #15
    mov     r1, #0
1:  str     r0, [r2, r1, lsl #2]
    add     r1, r1, #1
    cmp     r1, #16
    blo     1b
    mov     r0, #0
    str     r0, [r2, #5 * 4]
    ldr     r2, =F_BANK_FLG
    mov     r0, #1 << 5
    str     r0, [r2]

    @ SWI 03h, virtual sector 3 -> physical sector 5*64+3 = 0x143 -> 0x0800A180.
    mov     r0, #3
    mov     r1, #BUF_B
    swi     0x03
    mov     r3, #PARAM
    str     r0, [r3, #12]

    @ SWI 03h, virtual sector 0x43 (bank 1, not mapped): must fail and write nothing.
    mov     r0, #0x43
    mov     r1, #BUF_A
    swi     0x03
    mov     r3, #PARAM
    str     r0, [r3, #16]

    @ Unmap everything again.
    ldr     r2, =F_BANK_FLG
    mov     r0, #0
    str     r0, [r2]
    ldr     r2, =F_BANK_VAL
    mov     r1, #0
2:  str     r0, [r2, r1, lsl #2]
    add     r1, r1, #1
    cmp     r1, #16
    blo     2b

    mov     r3, #PARAM
    ldr     r0, =0x600D
    str     r0, [r3, #4]
out:
    ldmfd   sp!, {r0-r3, r12, lr}
    ldr     sp, saved_sp
    ldr     pc, orig_entry
    .ltorg
saved_sp:
    .word   0
orig_entry:                        @ last word of the image: the harness stores the kernel IRQ entry
    .word   0
