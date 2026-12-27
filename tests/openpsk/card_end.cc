// Testing how a card command ends, from the PS1 side of things. Mostly copied from card_cmd.cc
//   make -C tests/openpsk check      (OpenPSK, built from ../../openpsk; KERNEL=path overrides)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#define _close close
#define _dup dup
#define _dup2 dup2
#define _fileno fileno
#endif

#include "pocketstation.h"

using PCSX::PocketStation::PocketStation;

namespace {

constexpr uint64_t kSecond = 3997696;
constexpr uint64_t kSelectLead = 250;
constexpr uint64_t kByteGap = 100;
constexpr int kReadSector = 5;
constexpr int kWriteSector = 9;

using Bytes = std::vector<uint8_t>;

int failures = 0;

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) failures++;
}

Bytes readFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

struct Answer {
    Bytes reply;
    std::vector<bool> acked;
};

Answer command(PocketStation& dev, const Bytes& out) {
    Answer a;
    dev.comSetSelected(true);
    dev.runCycles(kSelectLead);
    for (uint8_t b : out) {
        dev.runCycles(kByteGap);
        dev.comBeginTransfer(b);
        for (int i = 0; i < 400 && !dev.comAcked(); i++) dev.runCycles(64);
        a.acked.push_back(dev.comAcked());
        a.reply.push_back(dev.comTakeReply());
        dev.comEndTransfer();
    }
    dev.comSetSelected(false);
    dev.runCycles(20000);
    return a;
}

// Every byte acknowledged but the last.
bool ackedToTheEnd(const Answer& a) {
    for (size_t i = 0; i + 1 < a.acked.size(); i++) {
        if (!a.acked[i]) return false;
    }
    return !a.acked.empty() && !a.acked.back();
}

bool holds(const Bytes& r, size_t at, const Bytes& expected) {
    return r.size() >= at + expected.size() && std::memcmp(r.data() + at, expected.data(), expected.size()) == 0;
}

Bytes readBytes(int sector) {
    Bytes c = {0x81, 0x52, 0x00, 0x00, uint8_t(sector >> 8), uint8_t(sector)};
    c.resize(140, 0x00);
    return c;
}

// The reply to a whole read, from the FLAG byte on.
Bytes readReply(uint8_t flag, int sector, const uint8_t* data) {
    const uint8_t msb = uint8_t(sector >> 8), lsb = uint8_t(sector);
    Bytes r = {flag, 0x5A, 0x5D, 0x00, 0x00, 0x5C, 0x5D, msb, lsb};
    uint8_t chk = msb ^ lsb;
    for (int i = 0; i < 128; i++) {
        r.push_back(data[i]);
        chk ^= data[i];
    }
    r.push_back(chk);
    r.push_back(0x47);
    return r;
}

Bytes writeBytes(int sector, const Bytes& data) {
    Bytes c = {0x81, 0x57, 0x00, 0x00, uint8_t(sector >> 8), uint8_t(sector)};
    uint8_t chk = uint8_t(sector >> 8) ^ uint8_t(sector);
    for (uint8_t b : data) {
        c.push_back(b);
        chk ^= b;
    }
    c.push_back(chk);
    c.resize(c.size() + 3, 0x00);
    return c;
}

void show(const Bytes& r) {
    std::printf("  reply:");
    for (size_t i = 0; i < r.size() && i < 12; i++) std::printf(" %02X", r[i]);
    std::printf("%s\n", r.size() > 12 ? " ..." : "");
}

// The command that follows another one: its first reply byte is FFh and it is answered normally.
void nextRead(PocketStation& dev, const char* after, uint8_t flag, int sector) {
    const Answer a = command(dev, readBytes(sector));
    const std::string name = std::string("after ") + after + ": ";
    show(a.reply);
    check(!a.reply.empty() && a.reply[0] == 0xFF, name + "the next command's first reply byte is FF");
    check(holds(a.reply, 1, readReply(flag, sector, dev.flashData() + sector * 128)) && ackedToTheEnd(a),
          name + "the next command (52h) is answered normally, its last byte unacknowledged");
}

struct RegWrite {
    std::string reg;
    unsigned long value;
    bool operator==(const RegWrite& o) const { return reg == o.reg && value == o.value; }
};

std::vector<RegWrite> writesOf(PocketStation& dev, const Bytes& out, const std::string& path) {
    std::fflush(stdout);
    const int console = _dup(_fileno(stdout));
    if (console < 0 || !std::freopen(path.c_str(), "w", stdout)) {
        std::fprintf(stderr, "cannot write %s\n", path.c_str());
        std::exit(2);
    }
    dev.setComTrace(true);
    command(dev, out);
    dev.setComTrace(false);
    std::fflush(stdout);
    _dup2(console, _fileno(stdout));
    _close(console);

    std::vector<RegWrite> writes;
    std::ifstream trace(path);
    for (std::string line; std::getline(trace, line);) {
        size_t at = line.find(" WR COM_");
        if (at == std::string::npos) at = line.find(" WR INT_ACK ");
        const size_t eq = line.find(" = ");
        if (at == std::string::npos || eq == std::string::npos) continue;
        at += 4;  // past " WR "
        writes.push_back({line.substr(at, eq - at), std::strtoul(line.c_str() + eq + 3, nullptr, 16)});
    }
    trace.close();
    std::remove(path.c_str());
    return writes;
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
    Bytes flash(128 * 1024);
    for (size_t i = 0; i < flash.size(); i++) flash[i] = uint8_t((i * 131) ^ (i >> 7));

    PocketStation dev;
    dev.setKernel(kernel.data(), kernel.size());
    dev.setFlash(flash.data(), flash.size());
    dev.reset();
    dev.setDocked(true);
    dev.runCycles(kSecond);

    uint8_t flag = 0x08;  // new card until the first sector write

    Answer a = command(dev, readBytes(kReadSector));
    show(a.reply);
    check(!a.reply.empty() && a.reply[0] == 0xFF, "after docking: the first reply byte is FF");
    check(holds(a.reply, 1, readReply(flag, kReadSector, dev.flashData() + kReadSector * 128)), "52h: answered");
    check(ackedToTheEnd(a), "52h: every byte acknowledged but the last");
    nextRead(dev, "52h", flag, kReadSector);

    Bytes data(128);
    for (int i = 0; i < 128; i++) data[i] = uint8_t(0xA5 ^ (i * 37));
    a = command(dev, writeBytes(kWriteSector, data));
    check(holds(a.reply, 1, {flag, 0x5A, 0x5D}) && holds(a.reply, a.reply.size() - 3, {0x5C, 0x5D, 0x47}) &&
              std::memcmp(dev.flashData() + kWriteSector * 128, data.data(), 128) == 0,
          "57h: answered, and the sector is in flash");
    check(ackedToTheEnd(a), "57h: every byte acknowledged but the last");
    flag = 0x00;
    nextRead(dev, "57h", flag, kWriteSector);

    a = command(dev, {0x81, 0x58, 0x00, 0x00, 0x00});
    check(holds(a.reply, 1, {flag, 0x02, 0x01, 0x01}), "58h: answered");
    check(ackedToTheEnd(a), "58h: every byte acknowledged but the last");
    nextRead(dev, "58h", flag, kReadSector);

    // dir_index FFFFh: read the current one back, request nothing.
    a = command(dev, {0x81, 0x59, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00});
    check(holds(a.reply, 1, {flag, 0x06}) && holds(a.reply, 5, {0x00, 0x00, 0x00, 0x00}), "59h: answered");
    check(ackedToTheEnd(a), "59h: every byte acknowledged but the last");
    nextRead(dev, "59h", flag, kReadSector);

    Bytes state = {0x81, 0x5A};
    state.resize(21, 0x00);
    a = command(dev, state);
    check(holds(a.reply, 1, {flag, 0x12}), "5Ah: answered");
    check(ackedToTheEnd(a), "5Ah: every byte acknowledged but the last");
    nextRead(dev, "5Ah", flag, kReadSector);

    // A read the PS1 gives up on in the middle of the data.
    Bytes part = readBytes(kReadSector);
    part.resize(60);
    a = command(dev, part);
    Bytes expected = readReply(flag, kReadSector, dev.flashData() + kReadSector * 128);
    expected.resize(part.size() - 1);
    check(holds(a.reply, 1, expected), "52h abandoned: answered as far as it went");
    nextRead(dev, "an abandoned read", flag, kReadSector);

    // A pad poll of the same port.
    a = command(dev, {0x01, 0x42, 0x00, 0x00, 0x00});
    show(a.reply);
    check(a.acked == std::vector<bool>(5, false), "pad poll: no byte is acknowledged");
    check(a.reply == Bytes(5, 0xFF), "pad poll: every reply byte is FF");
    nextRead(dev, "a pad poll", flag, kReadSector);

    const std::vector<RegWrite> end = {{"COM_MODE", 3},    {"COM_CTRL1", 0},   {"COM_CTRL2", 3}, {"COM_MODE", 6},
                                       {"COM_DATA", 0xFF}, {"INT_ACK", 0x40}, {"COM_CTRL1", 2}};
    std::vector<RegWrite> writes = writesOf(dev, readBytes(kReadSector), std::string(argv[0]) + ".trace");
    if (writes.size() > end.size()) writes.erase(writes.begin(), writes.end() - end.size());
    std::printf("  last writes:");
    for (const auto& w : writes) std::printf(" %s=%lX", w.reg.c_str(), w.value);
    std::printf("\n");
    check(writes == end, "52h: ends with the retail engine's seven COM/INT_ACK writes, in order");

    std::printf("%s\n", failures ? "FAILED" : "ALL PASSED");
    return failures ? 1 : 0;
}
