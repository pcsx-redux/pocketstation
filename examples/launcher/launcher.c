/*
 * Test launcher: OpenPSK with an application loader in place of its clock demo.
 *
 * OpenPSK cannot start applications yet (SWI 9 is a stub and there is no menu), so the examples
 * are verified on this kernel instead: OpenPSK's own vectors, SWIs and card-link engine, plus the
 * part a launch needs. At boot it brings the card link up if docked, finds the first PocketStation
 * executable on the card, maps its blocks to virtual flash at 0x02000000, records its dir_index
 * and calls its entrypoint in User mode with r0 = 0, as the retail menu does.
 */
#include "hardware.h"
#include "kernel_state.h"
#include "com.h"

#define F_BANK_FLG 0x06000008
#define F_BANK_VAL 0x06000100

extern const unsigned launcher_swi_table[];
void launch_app(unsigned entry) __attribute__((noreturn));

static unsigned flash16(unsigned addr) { return PSK_MMIO16(addr); }

/* Directory frame n (1..15) of the card, in physical flash. */
static unsigned dir_frame(unsigned n) { return FLASH_BASE_ABS + n * 128u; }

/* A first block whose title sector says "SC" and "MCX0"/"MCX1", with a "P" filename. */
static int is_executable(unsigned n) {
    unsigned dir = dir_frame(n);
    if ((PSK_MMIO(dir) & 0xFFu) != 0x51) return 0;
    if ((flash16(dir + 0x10) & 0xFFu) != 'P') return 0;  /* filename[6], at frame offset 10h */
    unsigned title = FLASH_BASE_ABS + n * 0x2000u;
    if (flash16(title) != ('S' | ('C' << 8))) return 0;
    if (flash16(title + 0x52) != ('M' | ('C' << 8))) return 0;
    unsigned x = flash16(title + 0x54);
    return x == ('X' | ('0' << 8)) || x == ('X' | ('1' << 8));
}

/* Map the file starting at block n to virtual banks 0, 1, ... following the directory chain. */
static void map_file(unsigned n) {
    unsigned vbank[16];
    for (int p = 0; p < 16; p++) vbank[p] = 0xF;
    unsigned enabled = 0, v = 0, block = n;
    while (block >= 1 && block <= 15 && v < 15) {
        vbank[block] = v++;
        enabled |= 1u << block;
        unsigned next = flash16(dir_frame(block) + 8);
        if (next == 0xFFFF) break;
        block = next + 1;
    }
    for (int p = 0; p < 16; p++) PSK_MMIO(F_BANK_VAL + p * 4) = vbank[p];
    PSK_MMIO(F_BANK_FLG) = enabled;
}

void main(void) {
    psk_int_unmask(INT_DOCKED);
    psk_enable_irq();
    psk_enable_fiq();
    openpsk_dock_service();
    PSK_RAM32(PSK_SWI_TABLE_PTR) = (unsigned)launcher_swi_table;

    for (unsigned n = 1; n <= 15; n++) {
        if (!is_executable(n)) continue;
        map_file(n);
        PSK_RAM16(PSK_CUR_DIR_INDEX) = (unsigned short)n;
        PSK_RAM16(PSK_APP_BLOCK) = (unsigned short)n;
        launch_app(PSK_MMIO(0x02000000u + 0x5C));
    }

    /* Nothing to run: a checkerboard says so on the LCD. */
    psk_lcd_enable();
    volatile unsigned *vram = psk_vram_rows();
    for (int r = 0; r < LCD_HEIGHT; r++) vram[r] = (r & 1) ? 0xAAAAAAAAu : 0x55555555u;
    for (;;) psk_sleep();
}

/* SWI 03h - FlashWriteVirtual(sector, src): a virtual sector number (0x02000000 = sector 0),
 * translated through F_BANK_VAL/F_BANK_FLG to a physical sector. */
unsigned launcher_flash_write_virtual(unsigned sector, unsigned src) {
    extern unsigned swi_handler_write_flash_absolute(unsigned dest, unsigned src);
    unsigned v = sector >> 6;
    unsigned enabled = PSK_MMIO(F_BANK_FLG);
    for (unsigned p = 0; p < 16; p++) {
        if ((enabled & (1u << p)) && (PSK_MMIO(F_BANK_VAL + p * 4) & 0xFu) == v) {
            return swi_handler_write_flash_absolute(FLASH_BASE_ABS + (p * 64 + (sector & 63)) * 128u,
                                                    src);
        }
    }
    return 1;
}

/* SWI 10h - FlashWritePhysical(sector, src): a physical sector number (0x08000000 = sector 0). */
unsigned launcher_flash_write_physical(unsigned sector, unsigned src) {
    extern unsigned swi_handler_write_flash_absolute(unsigned dest, unsigned src);
    if (sector >= 1024) return 1;
    return swi_handler_write_flash_absolute(FLASH_BASE_ABS + sector * 128u, src);
}
