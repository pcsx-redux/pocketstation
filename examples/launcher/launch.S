/*
 * The launcher's SWI table and the jump into the application.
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

    @ OpenPSK's table (openpsk/swi.S), except SWI 03h and 10h: OpenPSK takes a byte address
    @ there, applications pass a sector number.
    .section .rodata
    .align  2
    .global launcher_swi_table
launcher_swi_table:
    .word   swi_handler_reset
    .word   swi_handler_set_user_callback
    .word   swi_handler_invoke_callback
    .word   launcher_flash_write_virtual
    .word   swi_handler_set_clock_freq
    .word   swi_handler_default
    .word   swi_handler_get_pda_status
    .word   swi_handler_set_comflags_internal
    .word   swi_handler_app_block_control
    .word   swi_handler_default
    .word   swi_handler_read_serial
    .word   swi_handler_terminate_file_transfer
    .word   swi_handler_set_bcd_date_time
    .word   swi_handler_get_bcd_date
    .word   swi_handler_get_bcd_time
    .word   swi_handler_write_serial
    .word   launcher_flash_write_physical
    .word   swi_handler_control_ps_comm
    .word   swi_handler_default
    .word   swi_handler_get_ui_status
    .word   swi_handler_get_syscall_table
    .word   swi_handler_gated_select_byte
    .word   swi_handler_get_app_block
    .word   swi_handler_get_status_ptr
    .word   swi_handler_get_app_flag
    .word   swi_handler_default
    .word   swi_handler_magic
    .word   swi_handler_xform
    .rept   4
    .word   swi_handler_default
    .endr
