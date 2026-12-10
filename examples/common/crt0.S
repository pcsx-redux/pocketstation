/*
 * Application startup. The kernel calls the entrypoint in User mode with r0 = the launch
 * parameter and no return address. Set the user stack, copy .data, clear .bss, run main(param).
 */
    .section .text.start, "ax"
    .arm
    .global _start
_start:
    mov     r4, r0                 @ keep the launch parameter
    ldr     sp, =0x800             @ top of user RAM

    ldr     r0, =__data_load
    ldr     r1, =__data_start
    ldr     r2, =__data_end
1:  cmp     r1, r2
    ldrlo   r3, [r0], #4
    strlo   r3, [r1], #4
    blo     1b

    ldr     r0, =__bss_start
    ldr     r1, =__bss_end
    mov     r2, #0
2:  cmp     r0, r1
    strlo   r2, [r0], #4
    blo     2b

    mov     r0, r4
    bl      main
3:  b       3b
    .ltorg
