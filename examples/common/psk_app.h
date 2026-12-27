/*
 * PocketStation application header and helpers for the examples.
 *
 * A PocketStation executable is an ordinary memory card file whose title sector carries the
 * PocketStation entries at 50h..5Fh (psx-spx "Pocketstation File Header/Icons"). The kernel maps
 * the whole file to virtual flash at 0x02000000 and calls the entrypoint in User mode with r0 =
 * the launch parameter. The file regions, in order:
 *
 *   title sector (80h), PS1 colour icon (80h), function table (FUNC 80h+, padded to 80h),
 *   file viewer mono icon (none here), executable mono icon list (padded to 80h), body.
 *
 * Each region is its own .psk_header.N section; app.ld lays them out first, in N order.
 */
#pragma once

#include "hardware.h"

/* One Shift-JIS character for the title: space, digits and ASCII letters. */
#define PSK_SJ(c)                                                                                  \
    ((c) == ' ' ? 0x81 : 0x82),                                                                    \
        ((c) == ' '                  ? 0x40                                                        \
         : ((c) >= 'a' && (c) <= 'z') ? 0x81 + (c) - 'a'                                           \
         : ((c) >= 'A' && (c) <= 'Z') ? 0x60 + (c) - 'A'                                           \
                                      : 0x4F + (c) - '0')

struct psk_title {
    char id[2];                /* "SC" */
    unsigned char icon_flag;   /* 11h = one static colour icon frame */
    unsigned char block;       /* length of the file in blocks */
    unsigned char title[64];   /* Shift-JIS, zero padded */
    unsigned char reserved[12];
    unsigned short viewer_frames; /* 50h: 0 = the file viewer uses the first executable icon */
    char mcx[4];               /* 52h: "MCX0" */
    unsigned char exec_icons;  /* 56h: entries in the executable mono icon list */
    unsigned char funcs;       /* 57h: entries in the function table (FUNC 80h and up) */
    unsigned int reserved2;    /* 58h */
    unsigned int entry;        /* 5Ch: entrypoint in virtual flash (bit 0 = Thumb) */
    unsigned short clut[16];   /* 60h: colour icon palette */
};

struct psk_func {
    unsigned int len1;  /* parameter bytes the PS1 sends before the first call */
    unsigned int addr;  /* handler (bit 0 = Thumb) */
};

struct psk_exec_icon {
    unsigned short frames;  /* animation length */
    unsigned short delay;   /* 30 Hz units per frame */
    unsigned int addr;      /* icon frames, 32 words each, in virtual flash */
};

#define PSK_SECTION(n) __attribute__((section(".psk_header." #n), used, aligned(4)))

/* The file maps to 0x02000000: sector n of the file is at PSK_FILE + n * 128. */
#define PSK_FILE 0x02000000u

/* LCD: one 32-bit word per row, bit c = column c, 1 = dark pixel. */
static inline void psk_lcd_put(const unsigned int *rows) {
    volatile unsigned int *vram = (volatile unsigned int *)LCD_VRAM;
    for (int r = 0; r < LCD_HEIGHT; r++) vram[r] = rows[r];
}

/* Buttons, as live levels in INT_INPUT bits 0-4. */
#define PSK_BUTTON_FIRE  (1u << 0)
#define PSK_BUTTON_RIGHT (1u << 1)
#define PSK_BUTTON_LEFT  (1u << 2)
#define PSK_BUTTON_DOWN  (1u << 3)
#define PSK_BUTTON_UP    (1u << 4)

static inline unsigned psk_buttons(void) { return PSK_MMIO(INT_INPUT) & 0x1Fu; }

/* SWI 03h - FlashWriteVirtual(sector, src): sector numbers count from 0x02000000, so sector n
 * of the running file is n. Writes 80h bytes; returns 0 = ok, 1 = failed. */
static inline unsigned psk_flash_write_virtual(unsigned sector, const void *src) {
    register unsigned r0 __asm__("r0") = sector;
    register unsigned r1 __asm__("r1") = (unsigned)src;
    __asm__ volatile("swi #0x03" : "+r"(r0) : "r"(r1) : "r2", "r3", "memory");
    return r0;
}

_Static_assert(sizeof(struct psk_title) == 128, "title sector is 80h bytes");

/* The title sector. The entrypoint is crt0's _start; nblocks is the length of the file in 8 KiB
 * blocks, nfuncs the length of its function table. */
#define PSK_TITLE(nfuncs, ...) PSK_TITLE_BLOCKS(1, nfuncs, __VA_ARGS__)
#define PSK_TITLE_BLOCKS(nblocks, nfuncs, ...)                                                     \
    extern void _start(void);                                                                      \
    const struct psk_title psk_title PSK_SECTION(0) = {                                           \
        .id = {'S', 'C'},                                                                          \
        .icon_flag = 0x11,                                                                         \
        .block = (nblocks),                                                                        \
        .title = {__VA_ARGS__},                                                                    \
        .mcx = {'M', 'C', 'X', '0'},                                                               \
        .exec_icons = 1,                                                                           \
        .funcs = (nfuncs),                                                                         \
        .entry = (unsigned)&_start,                                                                \
        .clut = {0x8000, 0x7FFF, 0x03E0},                                                          \
    }

/* Each app supplies the 32x32 mono icon the PocketStation menu shows (common/psk_header.c lists
 * it in the executable icon list). */
extern const unsigned int psk_mono_icon[32];

/* SWI 11h - SetComOnOff(on): enable (1) or disable (0) the card link while the app runs. A
 * started application has it off; when undocked, enabling it only takes effect at the next dock. */
static inline void psk_set_com(unsigned on) {
    register unsigned r0 __asm__("r0") = on;
    __asm__ volatile("swi #0x11" : "+r"(r0) : : "r1", "r2", "r3", "memory");
}

/* SWI 05h - SenseAutoCom(): after a dock or undock edge, bring the card link up or down to match.
 * Call it once per frame. */
static inline void psk_sense_com(void) {
    register unsigned r0 __asm__("r0");
    __asm__ volatile("swi #0x05" : "=r"(r0) : : "r1", "r2", "r3", "memory");
}

/* SWI 01h - SetCallbacks(index, proc): index 1 = proc runs on every IRQ. */
static inline void psk_set_callback(unsigned index, void (*proc)(void)) {
    register unsigned r0 __asm__("r0") = index;
    register unsigned r1 __asm__("r1") = (unsigned)proc;
    __asm__ volatile("swi #0x01" : "+r"(r0) : "r"(r1) : "r2", "r3", "memory");
}

/* SWI 08h - PrepareExecute(flag, dir_index, param): with flag 1, sets what SWI 09h starts. */
static inline unsigned psk_prepare_execute(unsigned flag, unsigned dir_index, unsigned param) {
    register unsigned r0 __asm__("r0") = flag;
    register unsigned r1 __asm__("r1") = dir_index;
    register unsigned r2 __asm__("r2") = param;
    __asm__ volatile("swi #0x08" : "+r"(r0) : "r"(r1), "r"(r2) : "r3", "memory");
    return r0;
}

/* SWI 09h - DoExecute(flag): leave the application and start what SWI 08h named. */
static inline unsigned psk_do_execute(unsigned flag) {
    register unsigned r0 __asm__("r0") = flag;
    __asm__ volatile("swi #0x09" : "+r"(r0) : : "r1", "r2", "r3", "memory");
    return r0;
}

/* SWI 16h - GetDirIndex(): the first block of the running file. */
static inline unsigned psk_get_dir_index(void) {
    register unsigned r0 __asm__("r0");
    __asm__ volatile("swi #0x16" : "=r"(r0) : : "r1", "r2", "r3", "memory");
    return r0;
}
