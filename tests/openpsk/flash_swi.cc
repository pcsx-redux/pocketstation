// Flash-write SWIs (03h FlashWriteVirtual, 10h FlashWritePhysical) against psx-spx and the retail
// kernel: both take a SECTOR number, 03h translates it through F_BANK_VAL/F_BANK_FLG, both return
// 0 = okay / 1 = failed. stub.S makes the calls from inside the kernel's first IRQ after boot.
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
// WRAM 430h..76Fh: neither kernel wrote a nonzero byte there in 10 s from reset (measured; the
// retail GUI keeps data up to 42Fh and its user stack reaches down to 770h).
constexpr uint32_t kStub = 0x480, kParam = 0x580, kBufA = 0x5C0, kBufB = 0x640;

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
void wr32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }

bool sectorIs(const uint8_t* flash, unsigned sector, const uint8_t* want) {
    return std::memcmp(flash + sector * 128, want, 128) == 0;
}

void dumpSector(const char* name, const uint8_t* flash, unsigned sector) {
    std::printf("  %s sector %03Xh (%08Xh):", name, sector, 0x08000000u + sector * 128);
    for (int i = 0; i < 8; i++) std::printf(" %02X", flash[sector * 128 + i]);
    std::printf(" ...\n");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <kernel.bin> <stub.bin>\n", argv[0]);
        return 2;
    }
    const auto kernel = readFile(argv[1]);
    const auto stub = readFile(argv[2]);
    if (kernel.size() != 16384 || stub.empty() || stub.size() > kParam - kStub) {
        std::fprintf(stderr, "bad kernel (%zu bytes) or stub (%zu bytes)\n", kernel.size(), stub.size());
        return 2;
    }

    std::vector<uint8_t> flash(128 * 1024);
    for (size_t i = 0; i < flash.size(); i++) flash[i] = uint8_t((i * 131) ^ (i >> 7));
    const std::vector<uint8_t> before = flash;
    uint8_t bufA[128], bufB[128];
    for (int i = 0; i < 128; i++) {
        bufA[i] = uint8_t(0xA5 ^ (i * 37));
        bufB[i] = uint8_t(0x3C + i * 11);
    }

    PocketStation dev;
    dev.setKernel(kernel.data(), kernel.size());
    dev.setFlash(flash.data(), flash.size());
    dev.reset();
    dev.runCycles(kSecond);

    uint8_t* wram = dev.wramData();
    const uint32_t irqVector = rd32(wram + 0x18);
    const uint32_t kernelIrq = rd32(wram + 0x38);
    check(irqVector == 0xE59FF018, "kernel installed the IRQ vector as ldr pc,[pc,#18h]");
    std::memcpy(wram + kStub, stub.data(), stub.size());
    wr32(wram + kStub + stub.size() - 4, kernelIrq);
    std::memset(wram + kParam, 0xEE, 0x80);
    wr32(wram + kParam + 4, 0);
    std::memcpy(wram + kBufA, bufA, 128);
    std::memcpy(wram + kBufB, bufB, 128);
    wr32(wram + 0x38, kStub);

    for (int i = 0; i < 40 && rd32(wram + kParam + 4) != 0x600D; i++) dev.runCycles(kSecond / 8);
    const uint32_t done = rd32(wram + kParam + 4);
    const uint32_t r10 = rd32(wram + kParam + 8), r03 = rd32(wram + kParam + 12),
                   r03bad = rd32(wram + kParam + 16);
    std::printf("probe state %X; SWI 10h(91h) -> %X, SWI 03h(3) -> %X, SWI 03h(43h unmapped) -> %X\n",
                done, r10, r03, r03bad);
    check(done == 0x600D, "the probe ran to the end inside an IRQ");

    const uint8_t* f = dev.flashData();
    dumpSector("after", f, 0x91);
    dumpSector("after", f, 0x143);
    check(r10 == 0, "SWI 10h(sector 91h) returns 0");
    check(sectorIs(f, 0x91, bufA), "SWI 10h wrote physical sector 91h (08004880h)");
    check(r03 == 0, "SWI 03h(virtual sector 3) returns 0");
    check(sectorIs(f, 0x143, bufB), "SWI 03h wrote virtual sector 3 to physical 5*64+3 = 143h");
    check(sectorIs(f, 3, before.data() + 3 * 128), "SWI 03h left physical sector 3 untouched");
    check(r03bad == 1, "SWI 03h on an unmapped virtual sector returns 1");

    size_t changed = 0;
    for (unsigned s = 0; s < 1024; s++) {
        if (s == 0x91 || s == 0x143) continue;
        if (!sectorIs(f, s, before.data() + s * 128)) {
            if (changed++ < 4) dumpSector("unexpected write", f, s);
        }
    }
    check(changed == 0, "no other sector changed");

    std::printf("%s\n", failures ? "FAILED" : "ALL PASSED");
    return failures ? 1 : 0;
}
