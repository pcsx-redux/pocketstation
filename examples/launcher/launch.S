/*
 * The jump into the application.
 */
    .text
    .arm
    .global launch_app
launch_app:                        @ r0 = entrypoint; does not return
    mov     r4, r0
    mov     r1, #0x200             @ user RAM is zero filled when a game starts
    mov     r2, #0x800
    mov     r3, #0
1:  str     r3, [r1], #4
    cmp     r1, r2
    blo     1b
    msr     cpsr_c, #0x10          @ User mode, IRQ and FIQ enabled
    mov     sp, #0x800
    mov     r0, #0                 @ launch parameter: 0, as when started from the menu
    bx      r4
