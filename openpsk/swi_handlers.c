/*
 * OpenPSK SWI handlers (C side). These run in SVC mode, reached from the swi.S dispatcher via
 * `bx`, with arguments in r0-r3 and the result in r0 (standard SWI ABI). A C function is a valid
 * handler: AAPCS keeps args/result in r0-r3 and returns to the dispatcher's swi_return via lr, and
 * crt0 set the SVC stack (sp=0x180) so nested calls work.
 *
 * These are the first DOCUMENTED PocketStation SWIs (numbers from psx-spx docs/pocketstation.md):
 *   0Ch SetBcdDateTime(date,time)   0Dh GetBcdDate()   0Eh GetBcdTime()
 * The custom milestone SWIs (magic/xform) moved out of the way to 1Ah/1Bh so the documented
 * numbers sit at their real values.
 */
#include "hardware.h"

/* SWI 1 - Set user callback (PDA Kernel Spec, Table 3 #1). r0 = interrupt type (0 software,
 * 1 IRQ, 2 FIQ, 3 PS file-transfer-display), r1 = callback address (LSB = 1 if the callback is
 * Thumb code). Stores the address in the per-type slot at PSK_CALLBACK_BASE and returns the
 * previous value (0 if none). The SWI 2 dispatcher reads slot 0; irq.S reads slot 1. An out-of-range
 * type is a no-op returning 0. */
unsigned swi_handler_set_user_callback(unsigned type, unsigned addr) {
    if (type > PSK_CB_PSXFER) return 0;
    volatile unsigned *slot = (volatile unsigned *)(PSK_CALLBACK_BASE + type * 4u);
    unsigned prev = *slot;
    *slot = addr;
    return prev;
}

/* SWI 4 - Set system clock frequency (PDA Kernel Spec, Table 3 #4). r0 = new FREQ (1..8: 1=62kHz,
 * ... 7=4MHz, 8=8MHz; argument 0 is prohibited - set CLK_MODE.FREQ directly for 32kHz). Returns the
 * previous FREQ. Reads the current CLK_MODE.FREQ for the return value, then writes the new one.
 * (8 MHz auto-enables wait-state insertion on hardware; the emulator has no wait states. Don't drop
 * to <=2 MHz while docked or Memory Card comms break - that's the caller's responsibility per spec.) */
unsigned swi_handler_set_clock_freq(unsigned freq) {
    unsigned prev = PSK_MMIO(CLK_MODE) & 0xFu;
    PSK_MMIO(CLK_MODE) = freq & 0xFu;
    return prev;
}

/* The century is NOT in RTC_DATE (psx-spx: bits 24-31 are "Unknown? this is NOT used as century").
 * On real hardware it lives in battery-backed kernel RAM. OpenPSK doesn't model that store yet, so
 * GetBcdDate() synthesises a fixed 20th-of-2000s century. TODO: back this with kernel RAM. */
#define PSK_RTC_CENTURY 0x20u

/* SWI 0Eh - GetBcdTime(): seconds/minutes/hours/day-of-week, straight from RTC_TIME. */
unsigned swi_handler_get_bcd_time(void) {
    return PSK_MMIO(RTC_TIME);
}

/* SWI 0Dh - GetBcdDate(): day/month from RTC_DATE; the 4-digit year (bits 16-31) is RTC_DATE's
 * 2-digit year combined with the century byte (here a constant, see above). */
unsigned swi_handler_get_bcd_date(void) {
    return (PSK_MMIO(RTC_DATE) & 0x00FFFFFFu) | (PSK_RTC_CENTURY << 24);
}

/* Read the current BCD value of one RTC field (an RTC_FIELD_* selector) out of RTC_TIME/RTC_DATE. */
static unsigned rtc_read_field(int field) {
    unsigned time = PSK_MMIO(RTC_TIME);
    unsigned date = PSK_MMIO(RTC_DATE);
    switch (field) {
        case RTC_FIELD_SECOND: return  time        & 0xFFu;
        case RTC_FIELD_MINUTE: return (time >>  8) & 0xFFu;
        case RTC_FIELD_HOUR:   return (time >> 16) & 0xFFu;
        case RTC_FIELD_DOW:    return (time >> 24) & 0xFFu;
        case RTC_FIELD_DAY:    return  date        & 0xFFu;
        case RTC_FIELD_MONTH:  return (date >>  8) & 0xFFu;
        case RTC_FIELD_YEAR:   return (date >> 16) & 0xFFu;
        default:               return 0;
    }
}

/* Set one RTC field to a target BCD value the only way the hardware allows: select it via RTC_MODE
 * (with the RTC paused), then write RTC_ADJUST - which increments the selected field by one - until
 * a read-back matches. The read-back gate makes this robust to the emulator's current RTC_ADJUST
 * model (it drops every other write); on silicon the same loop converges at one write per
 * increment. The bound stops a runaway if a target is outside the field's wrap range.
 *
 * TODO: psx-spx says one must wait for the RTC IRQ (INT_INPUT.9) to fall before each RTC_ADJUST
 * write. The emulator doesn't enforce it yet, so we don't poll it - confirm the real handshake
 * against silicon. */
static void rtc_set_field(int field, unsigned target) {
    PSK_MMIO(RTC_MODE) = (unsigned)((field << 1) | 1);  /* select field, pause (bit0=1) */
    target &= 0xFFu;
    for (int guard = 0; guard < 512; guard++) {
        if (rtc_read_field(field) == target) return;
        PSK_MMIO(RTC_ADJUST) = 1;  /* the written value is ignored; the write itself increments */
    }
}

/* SWI 0Ch - SetBcdDateTime(date, time): date/time use the SWI 0Dh / 0Eh formats. Sets every field
 * through the RTC_MODE/RTC_ADJUST path with the RTC paused, then resumes the 1 Hz run. The return
 * is documented as garbage (r0 = RTC_DATE/10000h); we hand that back. */
unsigned swi_handler_set_bcd_date_time(unsigned date, unsigned time) {
    rtc_set_field(RTC_FIELD_SECOND, time);
    rtc_set_field(RTC_FIELD_MINUTE, time >> 8);
    rtc_set_field(RTC_FIELD_HOUR,   time >> 16);
    rtc_set_field(RTC_FIELD_DOW,    time >> 24);
    rtc_set_field(RTC_FIELD_DAY,    date);
    rtc_set_field(RTC_FIELD_MONTH,  date >> 8);
    rtc_set_field(RTC_FIELD_YEAR,   date >> 16);
    PSK_MMIO(RTC_MODE) = 0;  /* resume Run / 1 Hz, field selector back to 0 */
    return PSK_MMIO(RTC_DATE) >> 16;
}

/* ---- Flash memory write (SWI 03h FlashWriteVirtual, SWI 10h FlashWritePhysical) -----------------
 * Both SWIs take a SECTOR NUMBER (0..3FFh, 128 bytes each), not an address, and program one sector.
 * Result: 0 = okay, 1 = failed. The physical flash command/data interface lives at FLASH_BASE_ABS
 * for both calls; SWI 03h only differs in translating a virtual sector to a physical one first.
 *
 * Faithful program sequence (PDA Hardware Spec "Write accesses"). The spec also requires the system
 * clock be at 4 MHz with no wait cycles before the call; OpenPSK runs at the boot clock (clkMode 7),
 * which the emulator treats as 4 MHz, so no SetClockFreq is issued here. */
static unsigned flash_write_sector(unsigned sector, const unsigned char *src) {
    /* Contract checks: a sector inside the 128 KiB, a halfword-aligned src outside flash. */
    if (sector >= FLASH_SECTORS) return 1;
    if (((unsigned)src & 1u) != 0) return 1;
    if ((unsigned)src >= FLASH_BASE_ABS && (unsigned)src < FLASH_BASE_ABS + 0x20000u) return 1;
    const unsigned phys_dest = FLASH_BASE_ABS + sector * FLASH_SECTOR_BYTES;

    /* 1) Enable programming + page (sector) writes. */
    PSK_MMIO(FLASH_CTRL) = FLASH_ENPRG | FLASH_LOADPAGE;
    /* 2-4) JEDEC unlock (halfword writes to the two command addresses). */
    PSK_MMIO16(FLASH_UNLOCK_A) = 0xFFAA;
    PSK_MMIO16(FLASH_UNLOCK_B) = 0xFF55;
    PSK_MMIO16(FLASH_UNLOCK_A) = 0xFFA0;
    /* 5) Write the 64 halfwords of the target sector. */
    {
        volatile unsigned short *d = (volatile unsigned short *)phys_dest;
        const unsigned short *s = (const unsigned short *)src;
        for (int i = 0; i < FLASH_SECTOR_BYTES / 2; i++) d[i] = s[i];
    }
    /* Wait for completion (BUSY bit = 1 means done). Instant on the emulator; a real device takes
     * ~20 ms. */
    while ((PSK_MMIO(FLASH_CTRL) & FLASH_BUSY) == 0) { }
    /* 6) Disarm: disable programming + page writes. */
    PSK_MMIO(FLASH_CTRL) = 0;

    /* Compare the sector with the source; a mismatch is a failed write. */
    {
        volatile const unsigned short *d = (volatile const unsigned short *)phys_dest;
        const unsigned short *s = (const unsigned short *)src;
        for (int i = 0; i < FLASH_SECTOR_BYTES / 2; i++) {
            if (d[i] != s[i]) return 1;
        }
    }
    return 0;
}

/* SWI 10h - FlashWritePhysical(sector, src): r0 = physical sector number (sector 0 at 08000000h),
 * r1 = source buffer. Returns 0 = okay, 1 = failed. */
unsigned swi_handler_write_flash_absolute(unsigned sector, unsigned src) {
    return flash_write_sector(sector, (const unsigned char *)src);
}

/* SWI 03h - FlashWriteVirtual(sector, src): r0 = virtual sector number (sector 0 at 02000000h, the
 * running application's file), r1 = source buffer. Virtual bank v = sector / 64 is looked up in
 * F_BANK_VAL: the FIRST physical block p whose value equals v is taken, and it must be enabled in
 * F_BANK_FLG, else the call fails with 1 (the sector lies past the mapped file). The write then goes
 * to physical sector p * 64 + sector % 64 through SWI 10h. */
unsigned swi_handler_write_flash_relative(unsigned sector, unsigned src) {
    const unsigned vbank = sector / FLASH_BANK_SECTORS;
    for (unsigned p = 0; p < 16; p++) {
        if (PSK_MMIO(F_BANK_VAL + p * 4u) != vbank) continue;
        if ((PSK_MMIO(F_BANK_FLG) & (1u << p)) == 0) return 1;
        return flash_write_sector(p * FLASH_BANK_SECTORS + sector % FLASH_BANK_SECTORS,
                                  (const unsigned char *)src);
    }
    return 1;
}
