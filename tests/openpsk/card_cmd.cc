// Card commands 59h (prepare file execution) and 5Dh (download notification) against psx-spx
// "BU Command 59h / 5Dh", driven from the PS1 side of the COM link on a docked device.
//   make -C tests/openpsk check      (OpenPSK, built from ../../openpsk; KERNEL=path overrides)
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

#include "pocketstation.h"

using PCSX::PocketStation::PocketStation;

namespace {

constexpr uint64_t kSecond = 3997696;
constexpr uint32_t kComFlags = 0xC0, kDirIndex = 0xD0, kAppBlock = 0xD2, kAppArg = 0xD4, kCbPsXfer = 0xF8 + 3 * 4;
// WRAM 430h..76Fh is free in OpenPSK (see flash_swi.cc): the callback and its result word go there.
constexpr uint32_t kCallback = 0x480, kCbResult = 0x4C0;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

std::vector<uint8_t> readFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

uint32_t rd32(const uint8_t* p) { uint32_t v; std::memcpy(&v, p, 4); return v; }
uint16_t rd16(const uint8_t* p) { uint16_t v; std::memcpy(&v, p, 2); return v; }
void wr32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }

// One command as the PS1 clocks it: select, every byte with a wait for /ACK, deselect. The reply
// vector holds, per byte sent, the byte the device answered with during that exchange.
std::vector<uint8_t> command(PocketStation& dev, const std::vector<uint8_t>& out) {
    std::vector<uint8_t> reply;
    dev.comSetSelected(true);
    dev.runCycles(200);
    bool first = true;
    for (uint8_t b : out) {
        if (!first) dev.runCycles(150);
        first = false;
        dev.comBeginTransfer(b);
        for (int i = 0; i < 400 && !dev.comAcked(); i++) dev.runCycles(64);
        reply.push_back(dev.comTakeReply());
        dev.comEndTransfer();
    }
    dev.comSetSelected(false);
    dev.runCycles(20000);
    return reply;
}

std::vector<uint8_t> cmd59(uint16_t dir, uint32_t par) {
    return {0x81, 0x59, 0x00, uint8_t(dir >> 8), uint8_t(dir), uint8_t(par), uint8_t(par >> 8),
            uint8_t(par >> 16), uint8_t(par >> 24)};
}

std::vector<uint8_t> cmd5D(uint32_t val) { return {0x81, 0x5D, 0x00, uint8_t(val >> 16), uint8_t(val >> 8), uint8_t(val)}; }

// The reply bytes after the 81h select, i.e. FLAG onwards.
std::vector<uint8_t> tail(const std::vector<uint8_t>& r) { return {r.begin() + 1, r.end()}; }

void show(const char* name, const std::vector<uint8_t>& r) {
    std::printf("  %s reply:", name);
    for (uint8_t b : r) std::printf(" %02X", b);
    std::printf("\n");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <kernel.bin>\n", argv[0]);
        return 2;
    }
    const auto kernel = readFile(argv[1]);
    if (kernel.size() != 16384) {
        std::fprintf(stderr, "bad kernel (%zu bytes)\n", kernel.size());
        return 2;
    }
    std::vector<uint8_t> flash(128 * 1024, 0xFF);

    PocketStation dev;
    dev.setKernel(kernel.data(), kernel.size());
    dev.setFlash(flash.data(), flash.size());
    dev.reset();
    dev.setDocked(true);
    dev.runCycles(kSecond);

    uint8_t* wram = dev.wramData();
    check(rd32(wram + kComFlags) & (1u << 9), "docked: ComFlags.9 (communication possible) is set");

    // The current dir_index is the GUI's (0) after boot; pick a recognisable one so a reply that
    // returned the NEW value, or a constant, could not pass.
    wram[kDirIndex] = 0x34;
    wram[kDirIndex + 1] = 0x12;
    wr32(wram + kAppArg, 0xCAFEF00D);
    wram[kAppBlock] = 0x77;
    wram[kAppBlock + 1] = 0;
    const uint32_t cf0 = rd32(wram + kComFlags) & ~((1u << 10) | (1u << 11));
    wr32(wram + kComFlags, cf0);

    // 1. 59h FFFFh only reads the dir_index back.
    auto r = command(dev, cmd59(0xFFFF, 0x55667788));
    show("59h FFFFh", r);
    const uint8_t newCard = 0x08;  // FLAG: new card until the first sector write
    check(r.size() == 9 && tail(r) == std::vector<uint8_t>({newCard, 0x06, 0x12, 0x34, 0, 0, 0, 0}),
          "59h FFFFh: reply is FLAG, 06, dir_index hi/lo (1234h), 00 x4");
    check(!(rd32(wram + kComFlags) & (1u << 11)), "59h FFFFh: ComFlags.11 stays clear");
    check(rd16(wram + kAppBlock) == 0x77 && rd32(wram + kAppArg) == 0xCAFEF00D,
          "59h FFFFh: APP_BLOCK and APP_ARG unchanged");
    check(rd16(wram + kDirIndex) == 0x1234, "59h FFFFh: current dir_index unchanged");

    // 2. 59h with a file index stores it and raises the start-file request.
    r = command(dev, cmd59(0x0003, 0x11223344));
    show("59h 0003h", r);
    check(r.size() == 9 && tail(r)[1] == 0x06 && tail(r)[2] == 0x12 && tail(r)[3] == 0x34,
          "59h 0003h: reply carries the OLD dir_index (1234h)");
    check(rd16(wram + kAppBlock) == 3, "59h 0003h: APP_BLOCK == 3");
    check(rd32(wram + kAppArg) == 0x11223344, "59h 0003h: APP_ARG == 11223344h (parameter bytes LSB first)");
    check(rd32(wram + kComFlags) & (1u << 11), "59h 0003h: ComFlags.11 set");

    // 3. 5Dh: flags byte 00 sets ComFlags.10, anything else clears it.
    r = command(dev, cmd5D(0x000005));
    show("5Dh 000005h", r);
    check(r.size() == 6 && tail(r)[1] == 0x03 && tail(r)[2] == 0 && tail(r)[3] == 0 && tail(r)[4] == 0,
          "5Dh 00 00 05: reply is FLAG, 03, 00 x3");
    check(rd32(wram + kComFlags) & (1u << 10), "5Dh 00 00 05: ComFlags.10 set");
    r = command(dev, cmd5D(0x000100));
    check(!(rd32(wram + kComFlags) & (1u << 10)), "5Dh 00 01 00: ComFlags.10 clear");

    // 4. The slot-3 callback runs with r0 = the 24-bit value. ARM code written straight into WRAM:
    //   ldr r1,[pc,#4] ; str r0,[r1] ; bx lr ; .word result
    wr32(wram + kCallback + 0, 0xE59F1004);
    wr32(wram + kCallback + 4, 0xE5810000);
    wr32(wram + kCallback + 8, 0xE12FFF1E);
    wr32(wram + kCallback + 12, kCbResult);
    wr32(wram + kCbResult, 0xDEADBEEF);
    wr32(wram + kCbPsXfer, kCallback);
    r = command(dev, cmd5D(0xA1B2C3));
    std::printf("  callback result %08X\n", rd32(wram + kCbResult));
    check(rd32(wram + kCbResult) == 0x00A1B2C3, "5Dh A1 B2 C3: slot-3 callback ran with r0 = 00A1B2C3h");
    check(!(rd32(wram + kComFlags) & (1u << 10)), "5Dh A1 B2 C3: ComFlags.10 clear (flags byte B2 is nonzero)");
    wr32(wram + kCbResult, 0xDEADBEEF);
    wr32(wram + kCbPsXfer, 0);
    r = command(dev, cmd5D(0x000005));
    check(rd32(wram + kCbResult) == 0xDEADBEEF, "5Dh with no callback registered: nothing runs, no crash");
    check(r.size() == 6 && tail(r)[1] == 0x03, "5Dh after the callback is unregistered still answers");

    std::printf("%s\n", failures ? "FAILED" : "ALL PASSED");
    return failures ? 1 : 0;
}
