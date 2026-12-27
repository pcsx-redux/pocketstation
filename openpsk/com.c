/*
 * OpenPSK - card-link (COM) command engine.
 *
 * This is what makes OpenPSK a real PocketStation kernel rather than a sleep demo: its own
 * implementation of the serial card-link command engine the PlayStation drives. When the PDA is
 * docked in a PS Memory Card slot, the PS clocks SPI bytes at the device; the COM hardware raises a
 * FIQ (INT bit 6), and this engine answers - serving the standard PS1 Memory Card protocol
 * (read 0x52 / write 0x57 / get-id 0x53) in software, exactly as the retail kernel does.
 *
 * Reimplemented from the contract (the retail engine at 0x1058, the
 * com_exchange primitive at 0x1570, and card_read at 0x91E), NOT transliterated. The byte protocol
 * and the COM-register handshake are the parts that must match silicon; the control flow is ours.
 *
 * Model (verified by the COM-bridge work against the retail kernel):
 *   - COM_DATA is a single shift register each direction; COM_STAT2.bit0 (ready) is set when a host
 *     exchange completes and cleared when the kernel loads the next TX byte.
 *   - The whole command runs inside one FIQ invocation, busy-polling ready for each byte: the host
 *     feeds the next byte (another exchange) while the ARM core spins on ready between catch-up steps.
 *   - com_exchange(tx) loads TX, arms the link, and waits for the exchange to complete (bailing if the
 *     device is undocked or the link errors); the caller then reads COM_DATA for the received byte.
 *
 * On top of the card protocol it serves the PDA-specific commands: the state reports 0x58 (version)
 * and 0x5A (dir_index / ComFlags / serial / date / time), the start-file request 0x59, the download
 * notification 0x5D, and the FUNC execute handshake 0x5B/0x5C that is the FF8 Chocobo World sync.
 * Deferred to the next chunk (they need the application-FUNC dispatch / file directory): 0x50 and
 * 0x5E-0x5F.
 */
#include "hardware.h"
#include "kernel_state.h"
#include "com.h"

/* One SPI byte exchange. Loads tx, arms the link (COM_MODE 1 then 3), and waits for the transfer to
 * complete. Returns 0 = ok (the received byte is now in COM_DATA), 1 = abort (undocked or link error).
 * Mirrors the retail com_exchange@0x1570; the caller reads COM_DATA afterwards for the RX byte. */
static int com_exchange(unsigned tx) {
    PSK_MMIO(COM_CTRL2) = 1;
    PSK_MMIO(COM_DATA) = tx;
    PSK_MMIO(COM_MODE) = 1;
    PSK_MMIO(COM_MODE) = 3;
    for (;;) {
        if (!(PSK_MMIO(INT_INPUT) & INT_DOCKED)) { PSK_MMIO(COM_CTRL2) = 1; return 1; }
        if (PSK_MMIO(COM_STAT1) & 2u)            { PSK_MMIO(COM_CTRL2) = 1; return 1; }
        if (PSK_MMIO(COM_STAT2) & 1u)            { PSK_MMIO(COM_CTRL2) = 1; return 0; }
    }
}

static inline unsigned com_rx(void) { return PSK_MMIO(COM_DATA) & 0xFFu; }

/* The read's settle between the 0x5C and 0x5D acks, during which the 0x5C exchange stays
 * unacknowledged. Retail spends it in a 250-pass Thumb countdown run from the kernel ROM, 13 cycles
 * a pass (~3250 cycles, ~0.8 ms at 4 MHz). The same countdown compiled as ARM costs 21 cycles a
 * pass, since an ARM fetch from the ROM takes 2 cycles to Thumb's 1, and held /ACK back ~5300
 * cycles. That is past PCSX-Redux's 4096-cycle ack wait, so the host clocked the next byte early
 * and read 0x5C twice. The wait is now a fixed cycle count matching retail's: 406 passes of
 * SUBS + taken BNE at 8 cycles each from the ROM. */
static void ack_settle(void) {
    unsigned n = 406;
    __asm__ volatile("1: subs %0, %0, #1\n\tbne 1b" : "+r"(n) : : "cc");
}

/* Memory Card read (command 0x52). Entered after the engine has consumed the 0x81 device-select and
 * the 0x52 command byte and sent the 0x5A 0x5D id-ack. Drives the rest of the standard protocol:
 * receive the sector address (MSB,LSB), send the command ack (0x5C 0x5D), echo the address back,
 * stream the 128 data bytes of that sector from flash while accumulating an XOR checksum, then send
 * the checksum (XORed with the address bytes) and the 0x47 'G' end byte. */
static void card_read(void) {
    if (com_exchange(0)) return;
    unsigned msb = com_rx();
    if (com_exchange(0)) return;
    unsigned lsb = com_rx();
    if (com_exchange(0x5C)) return;
    ack_settle();
    if (com_exchange(0x5D)) return;
    if (msb >= 4) { com_exchange(0xFF); com_exchange(0xFF); return; }  /* address out of range */
    if (com_exchange(msb)) return;                  /* echo the address back to the host */
    if (com_exchange(lsb)) return;
    unsigned sector = (msb << 8) | lsb;
    const unsigned char *data = (const unsigned char *)(FLASH_BASE_ABS + sector * 128u);
    unsigned chk = 0;
    for (int i = 0; i < 128; i++) {
        if (com_exchange(data[i])) return;
        chk ^= data[i];
    }
    chk ^= msb; chk ^= lsb;
    if (com_exchange(chk)) return;
    com_exchange(0x47);                             /* 'G' = good */
}

/* Memory Card write (command 0x57). Symmetric to the read: receive the sector address, ack, then
 * receive 128 data bytes into the sector buffer (verifying the running checksum the host sends), and
 * if it matches program the flash sector. Reports the standard end byte: 'G' ok / 'N' bad checksum. */
/* Memory card FLAG (the status byte after the 0x81 select). 0x08 marks a new card: it is set after
 * an insertion and cleared by the first successful Write Sector, and only a removal and re-insertion
 * set it again (Pokket bu_test "FLAG MARKS A NEW CARD"). Zero-initialised .bss, so 0 = new card. */
static unsigned char card_written;

static void card_write(void) {
    if (com_exchange(0)) return;
    unsigned msb = com_rx();
    if (com_exchange(0)) return;
    unsigned lsb = com_rx();
    unsigned chk = msb ^ lsb;
    volatile unsigned char *buf = psk_ram8_p(PSK_SECTOR_BUF);
    for (int i = 0; i < 128; i++) {
        if (com_exchange(0)) return;
        unsigned b = com_rx();
        buf[i] = (unsigned char)b;
        chk ^= b;
    }
    if (com_exchange(0)) return;
    unsigned host_chk = com_rx();                   /* host's checksum byte */
    if (com_exchange(0x5C)) return;
    if (com_exchange(0x5D)) return;
    if (msb >= 4 || host_chk != chk) { com_exchange((host_chk != chk) ? 'N' : 0xFF); return; }
    /* program the sector into flash (absolute), then acknowledge */
    extern unsigned swi_handler_write_flash_absolute(unsigned sector, unsigned src);
    unsigned sector = (msb << 8) | lsb;
    unsigned ok = swi_handler_write_flash_absolute(sector, (unsigned)PSK_SECTOR_BUF);
    if (ok == 0) card_written = 1;                  /* FLAG reads 0x00 from now on */
    com_exchange(ok == 0 ? 0x47 : 'N');             /* 'G' ok / 'N' fail */
}

/* Memory Card get-id (command 0x53). Returns the fixed card identity / capacity descriptor that the
 * PS BIOS expects from a standard card: the 0x5C 0x5D ack followed by the card geometry bytes and
 * the 0x47 'G' end byte. */
static void card_getid(void) {
    static const unsigned char id[] = { 0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80, 0x00, 0x80, 0x47 };
    for (unsigned i = 0; i < sizeof(id); i++) {
        if (com_exchange(id[i])) return;
    }
}

/* ---- PDA state commands (0x58 / 0x5A) -----------------------------------------------------------
 * Neither takes the 0x5A 0x5D card id-ack: after the FLAG byte the device answers with a length
 * byte and then that many payload bytes, and stops driving the bus. Both are read-only reports of
 * kernel state, so they are the cheapest thing the PlayStation can ask a docked PDA. */

extern unsigned swi_handler_read_serial(void);
extern unsigned swi_handler_get_bcd_date(void);
extern unsigned swi_handler_get_bcd_time(void);

/* Card command 0x58 - "get an ID or version value or so" (psx-spx). Three fixed bytes: the length
 * of what follows (0x02) and two version values, which hardware reports as 01 01. This command is
 * also the PocketStation-vs-plain-card discriminator - a Sony Memory Card does not implement it. */
static void card_get_version(void) {
    static const unsigned char ver[] = { 0x02, 0x01, 0x01 };
    for (unsigned i = 0; i < sizeof(ver); i++) {
        if (com_exchange(ver[i])) return;
    }
}

/* Card command 0x5A - get dir_index, ComFlags, F_SN, date and time. One 0x12-byte block, in the
 * order psx-spx documents (and silicon confirms): the current dir_index big-endian, then FOUR
 * ComFlags bits expanded one-per-byte in the order 0,1,3,2 (the PS reads flash-write / speaker /
 * IR / LED that way round), then the 32-bit factory serial little-endian, then BCD day / month /
 * year / century, then BCD second / minute / hour / day-of-week.
 *
 * The date and time words are laid out byte-for-byte in that order already (GetBcdDate returns
 * day,month,year,century and GetBcdTime returns sec,min,hour,dow from low byte up), so both go out
 * little-endian exactly like the serial. */
static void card_get_state(void) {
    unsigned dir   = PSK_RAM16(PSK_CUR_DIR_INDEX);
    unsigned flags = psk_comflags();
    unsigned sn    = swi_handler_read_serial();
    unsigned date  = swi_handler_get_bcd_date();
    unsigned time  = swi_handler_get_bcd_time();

    unsigned char b[19];
    b[0]  = 0x12;                               /* length of the 18 bytes that follow */
    b[1]  = (unsigned char)(dir >> 8);          /* dir_index.bit8-15 */
    b[2]  = (unsigned char)dir;                 /* dir_index.bit0-7  */
    b[3]  = (unsigned char)((flags >> 0) & 1u); /* ComFlags.0 - flash write, 1=disabled */
    b[4]  = (unsigned char)((flags >> 1) & 1u); /* ComFlags.1 - speaker, 1=disabled */
    b[5]  = (unsigned char)((flags >> 3) & 1u); /* ComFlags.3 - IR transmit, 1=disabled */
    b[6]  = (unsigned char)((flags >> 2) & 1u); /* ComFlags.2 - LED, 1=disabled */
    for (int i = 0; i < 4; i++) b[7  + i] = (unsigned char)(sn   >> (8 * i));
    for (int i = 0; i < 4; i++) b[11 + i] = (unsigned char)(date >> (8 * i));
    for (int i = 0; i < 4; i++) b[15 + i] = (unsigned char)(time >> (8 * i));

    for (unsigned i = 0; i < sizeof(b); i++) {
        if (com_exchange(b[i])) return;
    }
}

/* ---- FUNC execute handshake (card commands 0x5B / 0x5C) - the PS<->PDA application sync ----------
 * The PlayStation invokes a numbered function on the PDA and exchanges a data block with it. Command
 * 0x5B transfers PS<-PDA (the PDA produces data), 0x5C transfers PS->PDA (the PDA consumes data).
 * Each calls the function's handler TWICE: pre-data (set up the buffer/length) then post-data (commit),
 * distinguished by mode bit 4 (0=pre, 1=post); mode bit 2 flags a bad transfer. This is the mechanism
 * FF8 Chocobo World uses to sync.
 *
 * Functions 0x00-0x7F are kernel built-ins (descriptor table in ROM); 0x80-0xFF are an application's
 * own handlers from its file header. OpenPSK has no application loaded yet, so only the kernel
 * built-ins resolve - currently FUNC 0x00 (read date/time), which is what the PS reads to sync the
 * clock. The application-FUNC routing (0x80-0xFF) lands with the app-launch layer; the full FF8
 * sync is then validated against a real capture from the hardware in the rig. */
typedef struct { unsigned ptr; unsigned len; } func_result;


/* FUNC 0x00 - read date/time. Pre-data fills the sector buffer with {date:u32, time:u32} (8 bytes,
 * the same {0x368 date, 0x390 time} the retail kernel returns); post-data is a no-op. */
static func_result func00_datetime(unsigned mode) {
    func_result r = { PSK_SECTOR_BUF, 8 };
    if (mode & 4u) { r.len = 0; return r; }             /* bad transfer */
    if (!(mode & 0x10u)) {                              /* pre-data (bit4 clear): produce the data */
        PSK_RAM32(PSK_SECTOR_BUF + 0) = swi_handler_get_bcd_date();
        PSK_RAM32(PSK_SECTOR_BUF + 4) = swi_handler_get_bcd_time();
    }
    return r;
}

/* Resolve a function number to {param-byte count (LEN1), handler}. Kernel built-ins only for now. */
typedef func_result (*func_handler)(unsigned mode);
static func_handler func_lookup(unsigned func, unsigned *len1) {
    switch (func) {
        case 0x00: *len1 = 0; return func00_datetime;
        default:   *len1 = 0; return 0;                 /* 0x01-0x7F builtin / 0x80+ app: not yet */
    }
}

/* Command 0x5B - execute function, transfer data PDA->PS. Read the function number + its LEN1 param
 * bytes, run the pre-data call to get {ptr,len}, send the length byte then the data, then post-data. */
static void func_exec_to_ps(void) {
    if (com_exchange(0xFF)) return;
    unsigned func = com_rx();
    if (func >= 0x100u) return;
    unsigned len1;
    func_handler h = func_lookup(func, &len1);
    if (!h) return;
    if (com_exchange(len1)) return;                     /* send LEN1 (param count) - retail two-length framing */
    volatile unsigned char *buf = psk_ram8_p(PSK_SECTOR_BUF);
    for (unsigned i = 0; i < len1; i++) {               /* read the LEN1 parameter bytes */
        if (com_exchange(0)) return;
        buf[i] = (unsigned char)com_rx();
    }
    func_result res = h(9u);                            /* pre-data (mode 0x09) */
    if (res.len == 0) return;
    unsigned len = res.len > 0x80u ? 0x80u : res.len;
    volatile unsigned char *d = psk_ram8_p(res.ptr);
    if (com_exchange(len)) return;                      /* length byte */
    for (unsigned i = 0; i < len; i++) {
        if (com_exchange(d[i])) return;                 /* the data */
    }
    if (com_exchange(0xFF)) return;                     /* end-of-transfer marker, then re-execute */
    h(0x11u);                                           /* post-data (mode 0x11) */
}

/* Command 0x5C - execute function, transfer data PS->PDA. Symmetric: pre-data gives the input buffer,
 * receive the data into it, post-data commits. (No consuming built-in yet; shell in place.) */
static void func_exec_from_ps(void) {
    if (com_exchange(0xFF)) return;
    unsigned func = com_rx();
    if (func >= 0x100u) return;
    unsigned len1;
    func_handler h = func_lookup(func, &len1);
    if (!h) return;
    if (com_exchange(len1)) return;                     /* send LEN1 (param count) - retail two-length framing */
    volatile unsigned char *buf = psk_ram8_p(PSK_SECTOR_BUF);
    for (unsigned i = 0; i < len1; i++) {
        if (com_exchange(0)) return;
        buf[i] = (unsigned char)com_rx();
    }
    func_result res = h(0x0Au);                         /* pre-data (mode 0x0A) */
    if (res.len == 0) return;
    unsigned len = res.len > 0x80u ? 0x80u : res.len;
    volatile unsigned char *d = psk_ram8_p(res.ptr);
    for (unsigned i = 0; i < len; i++) {
        if (com_exchange(0)) return;
        d[i] = (unsigned char)com_rx();
    }
    if (com_exchange(0xFF)) return;                     /* end-of-transfer marker, then re-execute */
    h(0x12u);                                           /* post-data (mode 0x12) */
}

/* Card command 0x59 - prepare file execution (psx-spx "BU Command 59h"). Length byte 0x06, then the
 * PS sends the new dir_index (MSB, LSB) while the device answers with the current one, then four
 * exec-parameter bytes (LSB first) answered with zero. A new dir_index of 0x0000..0x000F requests
 * the GUI or a file: store it and the parameter the way SWI 8 does and raise the start-file request
 * (ComFlags.11), which the GUI, not the kernel, acts on. Anything else (0x0010..0xFFFF) only reads
 * the current dir_index back; 0xFFFE's destroy-RTC request is not implemented and acts like 0xFFFF.
 *
 * Games read the current dir_index this way to see whether the device sits in the GUI (0) before a
 * download: Street Fighter Zero 3 sends 59 with FFFF and, with no answer, asks for the clock screen. */
static void card_prepare_execute(void) {
    unsigned cur = PSK_RAM16(PSK_CUR_DIR_INDEX);
    if (com_exchange(0x06)) return;
    if (com_exchange(cur >> 8)) return;
    unsigned dir = com_rx() << 8;
    if (com_exchange(cur & 0xFFu)) return;
    dir |= com_rx();
    unsigned par = 0;
    for (int i = 0; i < 4; i++) {
        if (com_exchange(0)) return;
        par |= com_rx() << (8 * i);
    }
    if (dir <= 0x000Fu) {
        PSK_RAM16(PSK_APP_BLOCK) = (unsigned short)dir;
        PSK_RAM32(PSK_APP_ARG) = par;
        psk_comflags_or(PSK_CF_APP_EXITED);         /* ComFlags.11: start-file request (psx-spx) */
    }
}

/* Card command 0x5D - download notification (psx-spx "BU Command 5Dh"). Length byte 0x03, then three
 * value bytes from the PS, MSB first (bits 16-23, the download flags 8-15, the duration 0-7), each
 * answered with zero. Flags 00h set ComFlags.10, anything else clears it; then the PS-transfer
 * callback (SetCallbacks slot 3), if one is registered, runs with r0 = the 24-bit value. */
static void card_download_notify(void) {
    if (com_exchange(0x03)) return;
    unsigned val = 0;
    for (int i = 0; i < 3; i++) {
        if (com_exchange(0)) return;
        val = (val << 8) | com_rx();
    }
    if (((val >> 8) & 0xFFu) == 0) psk_comflags_or(PSK_CF_FILE_TRANSFER);
    else                           psk_comflags_clr(PSK_CF_FILE_TRANSFER);
    unsigned cb = PSK_RAM32(PSK_CALLBACK_BASE + PSK_CB_PSXFER * 4u);
    if (cb) ((void (*)(unsigned))cb)(val);
}

/* Idle state of the link between commands: both COM_STAT2 events cleared, and COM_CTRL1 = 2 so
 * the next select of the slot (event bit 1) raises the COM FIQ. The PS1 selects ~60us before its
 * first byte completes, so the handler starts ahead of the byte, as the retail kernel's does. */
static void com_arm_for_select(void) {
    PSK_MMIO(COM_CTRL1) = 0;
    PSK_MMIO(COM_CTRL2) = 3;
    PSK_MMIO(COM_CTRL1) = 2;
}

/* End of a command: the retail engine's tail at 0x040011D0-0x040011F2, run after every select, even
 * one for the pad. The wait for the PS1 to release /SEL (retail 0x040007A8) comes first, because
 * COM_MODE bit 1 drives /ACK: while the slot is still selected, these writes would acknowledge the
 * command's last byte, or the pad's first. An undock ends the wait too, otherwise the FIQ would never
 * return. COM_MODE = 6 then turns the data output off and COM_DATA = 0xFF replaces the last reply
 * byte, so the PS1 reads 0xFF for the first byte of the next command. */
static void com_end_command(void) {
    while (!(PSK_MMIO(COM_STAT1) & 2u) && (PSK_MMIO(INT_INPUT) & INT_DOCKED)) {
    }
    PSK_MMIO(COM_MODE) = 3;
    (void)PSK_MMIO(COM_STAT1);
    PSK_MMIO(COM_CTRL1) = 0;
    PSK_MMIO(COM_CTRL2) = 3;
    PSK_MMIO(COM_MODE) = 6;
    PSK_MMIO(COM_DATA) = 0xFF;
    PSK_MMIO(INT_ACK) = INT_COM;
    PSK_MMIO(COM_CTRL1) = 2;
}

static void com_command(void);

/* COM FIQ service body (called from fiq.S on INT bit 6). Runs one whole card command, if ComFlags.9
 * (communication possible) is set, then puts the link back to idle. */
void openpsk_com_service(void) {
    if (psk_comflags() & PSK_CF_COMM_POSSIBLE) com_command();
    com_end_command();
}

/* One whole card command, from the select to its last byte. */
static void com_command(void) {
    PSK_MMIO(COM_CTRL2) = 1;
    PSK_MMIO(COM_CTRL1) = 3;

    /* Wait (bounded) for the first byte; the FIQ was raised by the select, ahead of it. A release
     * of /SEL (COM_STAT1 bit 1) before any byte means the PS1 talked to the pad of this port. */
    int tries = 2000;
    while (tries > 0) {
        if (!(PSK_MMIO(INT_INPUT) & INT_DOCKED)) return;
        if (PSK_MMIO(COM_STAT1) & 2u) return;
        if (PSK_MMIO(COM_STAT2) & 1u) break;
        tries--;
    }
    if (tries == 0) return;
    PSK_MMIO(COM_CTRL2) = 1;

    if (com_rx() != 0x81) return;                   /* device-select: must address the card */
    if (com_exchange(card_written ? 0x00 : 0x08)) return; /* FLAG status byte; RX = the command byte */
    unsigned cmd = com_rx();

    if (cmd == 0x52 || cmd == 0x57 || cmd == 0x53) {
        if (com_exchange(0x5A)) return;             /* card id-ack bytes */
        if (com_exchange(0x5D)) return;
        psk_comflags_or(PSK_CF_CMD_IN_PROGRESS);
        if (cmd == 0x52)      card_read();
        else if (cmd == 0x57) card_write();
        else                  card_getid();
        psk_comflags_clr(PSK_CF_CMD_IN_PROGRESS);
    } else if (cmd == 0x58 || cmd == 0x5A) {        /* PDA state reports (no 5A/5D ack) */
        psk_comflags_or(PSK_CF_CMD_IN_PROGRESS);
        if (cmd == 0x58) card_get_version();
        else             card_get_state();
        psk_comflags_clr(PSK_CF_CMD_IN_PROGRESS);
    } else if (cmd == 0x5B || cmd == 0x5C) {        /* FUNC execute (no 5A/5D ack, handler runs directly) */
        psk_comflags_or(PSK_CF_CMD_IN_PROGRESS);
        if (cmd == 0x5B) func_exec_to_ps();
        else             func_exec_from_ps();
        psk_comflags_clr(PSK_CF_CMD_IN_PROGRESS);
    } else if (cmd == 0x59 || cmd == 0x5D) {        /* start-file request / download notification */
        psk_comflags_or(PSK_CF_CMD_IN_PROGRESS);
        if (cmd == 0x59) card_prepare_execute();
        else             card_download_notify();
        psk_comflags_clr(PSK_CF_CMD_IN_PROGRESS);
    }
    /* else: the remaining PDA commands (0x50, 0x5E, 0x5F) - next chunk. */
}

/* Enter card-link communication mode: initialize the COM hardware, unmask the COM FIQ, and set
 * ComFlags.9 (communication possible). The retail kernel reaches this state through the docking
 * handshake (the dock IRQ sets ComFlags.8, then SWI 17 / SetComOnOff enables the link); OpenPSK
 * exposes the enable directly here for now - the docking state machine that drives it is the next
 * chunk. After this the caller must have FIQs enabled at the CPU (psk_enable_fiq). */
void openpsk_comm_enable(void) {
    PSK_MMIO(COM_MODE) = 2;
    PSK_MMIO(COM_DATA) = 0xFF;
    com_arm_for_select();
    PSK_MMIO(INT_MASK_SET) = INT_COM;               /* enable the COM FIQ (bit 6) */
    psk_comflags_or(PSK_CF_COMM_POSSIBLE);
}

/* Leave card-link communication mode (SetComOnOff(0), retail comm_disable@0x11F8): disable the COM
 * FIQ, reset the COM hardware to idle, and clear ComFlags.9 so the command engine stops answering. */
void openpsk_comm_disable(void) {
    PSK_MMIO(INT_MASK_CLR) = INT_COM;               /* disable the COM FIQ */
    PSK_MMIO(INT_ACK) = INT_COM;                    /* clear any latched COM request */
    PSK_MMIO(COM_MODE) = 2;
    PSK_MMIO(COM_CTRL1) = 0;
    PSK_MMIO(COM_CTRL2) = 3;
    PSK_MMIO(COM_DATA) = 0xFF;
    psk_comflags_clr(PSK_CF_COMM_POSSIBLE);         /* communication no longer possible */
}

/* Docking sense (INT bit 11). The dock line is an interrupt source that fires on BOTH edges; the
 * live level in INT_INPUT says which one just happened, and the kernel owns the ComFlags that
 * follow from it. irq.S calls this whenever the dock latch is among the pending requests, and main
 * calls it once at boot so a device that powers up already docked is not left waiting for an edge.
 *
 * On INSERTION the PlayStation takes over the power budget, so all four device gates go to
 * disabled (ComFlags bits 0-3, active low: set = disabled). An application must not assume it can
 * drive the speaker, the LED, the IR or the flash while docked - the PS re-enables a device only
 * if the current draw fits, which is exactly why the flags exist and why a docked PDA reports
 * 01 01 01 01 through card command 0x5A. On REMOVAL the PDA owns its own power again and the gates
 * go back to enabled. Either edge raises the insertion/removal event flag (ComFlags.8).
 *
 * The retail kernel splits this: the dock IRQ raises ComFlags.8 and the GUI's per-frame SWI 5
 * (SenseAutoCom) consumes it and calls SetComOnOff. OpenPSK has no shell to run that poll yet, so
 * the link is brought up and down here directly - the flag is still raised for whoever reads it. */
void openpsk_dock_service(void) {
    psk_comflags_or(PSK_CF_INSERTED);               /* an insertion/removal edge happened */
    card_written = 0;                               /* FLAG reads 0x08 again: a new card */
    if (PSK_MMIO(INT_INPUT) & INT_DOCKED) {
        psk_comflags_or(PSK_CF_DEVICES_DIS);        /* docked: the PS owns the power budget */
        openpsk_comm_enable();
    } else {
        psk_comflags_clr(PSK_CF_DEVICES_DIS);       /* undocked: the PDA owns its devices again */
        openpsk_comm_disable();
    }
}

/* SWI 17 - Control PlayStation communication (PDA Kernel Spec, Table 3 #17). r0 != 0 enables the
 * card link (SetComOnOff(1)), r0 == 0 disables it. The retail kernel only completes the enable when
 * docked (it is driven from the docking sense); OpenPSK exposes the enable directly until the
 * docking state machine / shell lands. */
unsigned swi_handler_control_ps_comm(unsigned on) {
    if (on) openpsk_comm_enable();
    else    openpsk_comm_disable();
    return 0;
}
