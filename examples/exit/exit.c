/*
 * Exit: show the state the kernel started the application in, and go back to the menu on Fire.
 *
 *   row 4    low byte of CPSR: 10h is User mode, ARM code, IRQ and FIQ enabled
 *   row 6    the launch parameter, 0 when started from the menu
 *   row 8    dir_index, the first block of this file (SWI 16h)
 *   row 10   user RAM 200h-6FFh, all its words ORed together: empty when it was zero filled
 *   row 12   filled by the IRQ callback, which is in the second block of the file
 *   row 14   one pixel for each time DoExecute came back, r0 unchanged, instead of leaving
 */
#include "psk_app.h"

PSK_TITLE_BLOCKS(2, 0, PSK_SJ('E'), PSK_SJ('X'), PSK_SJ('I'), PSK_SJ('T'));

const unsigned int psk_mono_icon[32] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0x00FFFF00u, 0x00800100u, 0x00800100u, 0x00800100u, 0x00800100u, 0x00800100u,
    0x00800100u, 0x00800100u, 0x00800100u, 0x00800100u, 0x00800100u, 0x00800100u, 0x00800100u, 0x00800100u,
    0x00800100u, 0x00FFFF00u, 0, 0, 0, 0, 0, 0, 0, 0,
};

/* Runs once per second, from the RTC interrupt. The kernel saves r0, r1 and r12 for it, and
 * acknowledges the interrupt. */
__attribute__((naked, section(".psk_block2"))) static void tick(void) {
    __asm__ volatile(
        "mov r0, #0x0D000000\n\t"
        "orr r0, r0, #0x100 + 12 * 4\n\t" /* LCD_VRAM, row 12 */
        "mvn r1, #0\n\t"
        "str r1, [r0]\n\t"
        "bx  lr");
}

/* This app has no .data or .bss, and its stack stays above 700h. */
#define RAM_START 0x200u
#define RAM_END 0x700u

int main(unsigned param) {
    volatile unsigned *rows = psk_vram_rows();
    unsigned cpsr, ram = 0, came_back = 0;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    for (unsigned a = RAM_START; a < RAM_END; a += 4) {
        ram |= PSK_MMIO(a);
        PSK_MMIO(a) = 0xA5A5A5A5u; /* what the next start has to clear */
    }
    for (int r = 0; r < LCD_HEIGHT; r++) rows[r] = 0;
    rows[4] = cpsr & 0xFFu;
    rows[6] = param;
    rows[8] = psk_get_dir_index();
    rows[10] = ram;
    PSK_MMIO(LCD_MODE) = LCD_MODE_ENABLED;
    psk_set_callback(1, tick);
    PSK_MMIO(INT_MASK_SET) = INT_RTC;

    for (;;) {
        /* A whole press: the one that started the app may still be held, and the retail menu acts on
         * a key which is down when it starts. */
        while (psk_buttons() & PSK_BUTTON_FIRE) psk_sense_com();
        while (!(psk_buttons() & PSK_BUTTON_FIRE)) psk_sense_com();
        while (psk_buttons() & PSK_BUTTON_FIRE) psk_sense_com();

        psk_set_com(1);
        psk_prepare_execute(1, 0, psk_get_dir_index() + 0x30);
        unsigned r0 = psk_do_execute(0);
        /* Still here: the device is docked. */
        came_back = came_back << 1 | (r0 == 0);
        rows[14] = came_back;
    }
}
