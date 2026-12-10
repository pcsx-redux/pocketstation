/*
 * Card exchange with a PS1 program, over the plain memory card link.
 *
 * The last two sectors of this file are a mailbox. The PS1 writes a request into sector 62 with a
 * standard Write Sector (57h); the app sees it appear in its own flash, writes the reply into
 * sector 63 with SWI 03h, and the PS1 reads it back with Read Sector (52h). The same reply is also
 * offered as FUNC 80h, for a PS1 that uses the PocketStation command 5Bh instead.
 *
 * Request: "PS1>", a sequence number (1..255), 123 payload bytes.
 * Reply:   "PSK<", the same sequence number, each payload byte XORed with 5Ah.
 */
#include "psk_app.h"

PSK_TITLE(1, PSK_SJ('E'), PSK_SJ('X'), PSK_SJ('C'), PSK_SJ('H'), PSK_SJ('A'), PSK_SJ('N'), PSK_SJ('G'),
          PSK_SJ('E'));

#define INBOX_SECTOR 62
#define OUTBOX_SECTOR 63
#define REQUEST_MAGIC 0x3E315350u /* "PS1>" */
#define REPLY_MAGIC 0x3C4B5350u   /* "PSK<" */

/* The mailbox sectors, at the end of the file's block (app.ld places .psk_data there). */
const unsigned int psk_mailbox[64] __attribute__((section(".psk_data"), used)) = {0};
static const volatile unsigned int *const inbox = (const volatile unsigned int *)(PSK_FILE + INBOX_SECTOR * 128);

static unsigned int reply[32];

/* FUNC 80h: hand the last reply to the PS1 (command 5Bh). Runs in the kernel's FIQ. */
struct func_result {
    unsigned addr;
    unsigned len;
};
static struct func_result func80_result;

static unsigned func80(unsigned flags, unsigned params) {
    (void)params;
    if (flags & 4) return 0; /* the transfer went wrong */
    func80_result.addr = (unsigned)reply;
    func80_result.len = sizeof(reply);
    return (unsigned)&func80_result;
}

const struct psk_func psk_funcs[16] PSK_SECTION(2) = {
    {0, (unsigned)func80},
};

const unsigned int psk_mono_icon[32] = {
    0, 0, 0, 0, 0, 0, 0x00100000u, 0x00300000u, 0x00700000u, 0x00FFFF00u, 0x00FFFF00u, 0x00700000u,
    0x00300000u, 0x00100000u, 0, 0, 0, 0, 0x00000800u, 0x00000C00u, 0x00000E00u, 0x00FFFF00u,
    0x00FFFF00u, 0x00000E00u, 0x00000C00u, 0x00000800u, 0, 0, 0, 0, 0, 0,
};

/* The LCD shows one pixel per answered request along the middle row, inside a border. */
static void show(unsigned answered) {
    unsigned rows[LCD_HEIGHT];
    for (int r = 0; r < LCD_HEIGHT; r++) rows[r] = (r == 0 || r == LCD_HEIGHT - 1) ? 0xFFFFFFFFu : 0x80000001u;
    for (unsigned i = 0; i < answered && i < 30; i++) rows[16] |= 1u << (i + 1);
    psk_lcd_put(rows);
}

int main(void) {
    unsigned last = 0, answered = 0;
    PSK_MMIO(LCD_MODE) = LCD_MODE_ENABLED;
    show(0);
    psk_set_com(1);
    for (;;) {
        psk_sense_com(); /* follow docking: the link starts off when an app is launched */
        /* Flash is read in words: byte reads are not safe on all of it. */
        if (inbox[0] != REQUEST_MAGIC) continue;
        unsigned seq = inbox[1] & 0xFFu;
        if (seq == 0 || seq == last) continue;

        reply[0] = REPLY_MAGIC;
        for (int i = 1; i < 32; i++) reply[i] = inbox[i] ^ 0x5A5A5A5Au;
        reply[1] = (reply[1] & ~0xFFu) | seq;
        if (psk_flash_write_virtual(OUTBOX_SECTOR, reply) != 0) continue;
        last = seq;
        show(++answered);
    }
}
