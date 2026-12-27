// Headless checks for the examples. Boots a kernel with a card image, starts an example from its
// menu, drives it the way the hardware would (time, buttons, the PS1 side of the card link) and
// compares what comes back.
//   check hello|buttons|exchange|exit <kernel.bin> <card.mcd> [--openpsk] <menu steps>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "pocketstation.h"

using PCSX::PocketStation::PocketStation;

namespace {

constexpr uint64_t kSecond = 3997696;  // ARM7 cycles per second at the boot clock
int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

std::vector<uint8_t> readFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// ---- LCD -----------------------------------------------------------------------------------------

using Frame = std::vector<std::string>;  // 32 rows of 32 characters, '#' = dark pixel

Frame lcd(const PocketStation& dev) {
    Frame f(32, std::string(32, '.'));
    const uint8_t* v = dev.vram();
    for (int y = 0; y < 32; y++) {
        for (int x = 0; x < 32; x++) {
            if (v[y * 4 + x / 8] & (1 << (x % 8))) f[y][x] = '#';
        }
    }
    return f;
}

bool sameFrame(const char* what, const Frame& got, const Frame& want) {
    if (got == want) return true;
    std::printf("  %s: LCD differs (got | want)\n", what);
    for (int y = 0; y < 32; y++) {
        std::printf("  %s | %s%s\n", got[y].c_str(), want[y].c_str(), got[y] == want[y] ? "" : "  <");
    }
    return false;
}

// ---- the PS1 side of the card link ---------------------------------------------------------------

struct Reply {
    std::vector<uint8_t> bytes;
    std::vector<bool> acked;
};

void select(PocketStation& dev) {
    dev.comSetSelected(true);
    // The kernel takes its FIQ at the select and waits for the first byte. The retail kernel gives
    // up after roughly 1000 cycles (measured: a 1000-cycle lead plus a 150-cycle gap gets no
    // answer, 500 does); the PS1 selects about 60 us (~240 cycles) before its first byte completes.
    dev.runCycles(200);
}

void deselect(PocketStation& dev) {
    dev.comSetSelected(false);
    dev.runCycles(20000);
}

// One command: select, every byte with a wait for /ACK, deselect.
Reply command(PocketStation& dev, const std::vector<uint8_t>& out) {
    Reply r;
    select(dev);
    bool first = true;
    for (uint8_t b : out) {
        // The PS1 clocks the next byte some time after the /ACK. The retail kernel misses the
        // command byte when it comes straight after the ack (measured: 0 and 1000 cycles fail,
        // 50 to 300 work), so leave 150.
        if (!first) dev.runCycles(150);
        first = false;
        dev.comBeginTransfer(b);
        bool acked = false;
        for (int i = 0; i < 400 && !acked; i++) {
            dev.runCycles(64);
            acked = dev.comAcked();
        }
        r.bytes.push_back(dev.comTakeReply());
        r.acked.push_back(acked);
        dev.comEndTransfer();
    }
    deselect(dev);
    return r;
}

// What came back, for a failed command: each reply byte, '+' if the card acknowledged it.
void dump(const char* what, const Reply& r) {
    std::printf("  %s:", what);
    for (size_t i = 0; i < r.bytes.size(); i++) std::printf(" %02X%c", r.bytes[i], r.acked[i] ? '+' : '-');
    std::printf("\n");
}

// Write Sector (57h): 81 57 00 00 MSB LSB, 128 data bytes, checksum, then three bytes for the
// 5C 5D 47 status. True when the card answered 47h ('G').
bool writeSector(PocketStation& dev, int sector, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> c = {0x81, 0x57, 0x00, 0x00, uint8_t(sector >> 8), uint8_t(sector)};
    uint8_t chk = uint8_t(sector >> 8) ^ uint8_t(sector);
    for (uint8_t b : data) {
        c.push_back(b);
        chk ^= b;
    }
    c.push_back(chk);
    c.resize(c.size() + 3, 0x00);
    const Reply r = command(dev, c);
    const size_t n = r.bytes.size();
    const bool ok = r.bytes[n - 3] == 0x5C && r.bytes[n - 2] == 0x5D && r.bytes[n - 1] == 0x47;
    if (!ok) dump("57h reply", r);
    return ok;
}

// Read Sector (52h). The data starts after the "5D MSB LSB" echo; it is located from the echo, not
// from a fixed index. Returns an empty vector if the read did not end in a good checksum and 47h.
std::vector<uint8_t> readSector(PocketStation& dev, int sector) {
    const uint8_t msb = uint8_t(sector >> 8), lsb = uint8_t(sector);
    std::vector<uint8_t> c = {0x81, 0x52, 0x00, 0x00, msb, lsb};
    c.resize(6 + 4 + 128 + 2 + 4, 0x00);
    const Reply r = command(dev, c);
    for (size_t k = 6; k + 3 + 128 + 1 < r.bytes.size(); k++) {
        if (r.bytes[k] != 0x5D || r.bytes[k + 1] != msb || r.bytes[k + 2] != lsb) continue;
        std::vector<uint8_t> data(r.bytes.begin() + k + 3, r.bytes.begin() + k + 3 + 128);
        uint8_t chk = msb ^ lsb;
        for (uint8_t b : data) chk ^= b;
        if (r.bytes[k + 3 + 128] != chk || r.bytes[k + 4 + 128] != 0x47) break;
        return data;
    }
    dump("52h reply", r);
    return {};
}

// ---- menu navigation ------------------------------------------------------------------------------

// One step of a button script: "w0.5" waits half a second; F R L D U taps Fire, Right, Left,
// Down or Up (held 0.1 s, then 0.4 s to settle); "dock"/"undock" move the device. Each step's
// frame goes to <dir>/<NN>-<step>.txt when dir is set.
int frameNo = 0;

void saveFrame(const PocketStation& dev, const std::string& dir, const std::string& step) {
    if (dir.empty()) return;
    char name[64];
    std::snprintf(name, sizeof(name), "/%02d-%s.txt", frameNo++, step.c_str());
    std::ofstream f(dir + name);
    f << "step " << step << ", lcd " << (dev.lcdEnabled() ? "on" : "off") << "\n";
    for (const auto& row : lcd(dev)) f << row << "\n";
}

bool step(PocketStation& dev, const std::string& s) {
    static const std::string keys = "FRLDU";
    if (s.rfind("exec", 0) == 0) {
        // BU command 59h: ask the kernel to start the file at dir_index N (the PS1's McxExecApl).
        const int n = std::stoi(s.substr(4));
        command(dev, {0x81, 0x59, 0x00, uint8_t(n >> 8), uint8_t(n), 0x00, 0x00, 0x00, 0x00});
        dev.runCycles(kSecond / 2);
    } else if (s == "dock" || s == "undock") {
        dev.setDocked(s == "dock");
        dev.runCycles(kSecond / 2);
    } else if (s.size() > 1 && s[0] == 'w') {
        dev.runCycles(uint64_t(std::stod(s.substr(1)) * kSecond));
    } else if (!s.empty() && keys.find(s[0]) != std::string::npos && (s.size() == 1 || s[1] == ':')) {
        const double hold = s.size() > 2 ? std::stod(s.substr(2)) : 0.1;
        dev.setButtons(1u << keys.find(s[0]));
        dev.runCycles(uint64_t(hold * kSecond));
        dev.setButtons(0);
        dev.runCycles(kSecond * 2 / 5);
    } else {
        std::fprintf(stderr, "bad step %s\n", s.c_str());
        return false;
    }
    return true;
}

PocketStation* boot(const std::vector<uint8_t>& kernel, const std::vector<uint8_t>& card) {
    auto* dev = new PocketStation;
    dev->setKernel(kernel.data(), kernel.size());
    dev->setFlash(card.data(), card.size());
    dev->reset();
    dev->runCycles(kSecond);
    return dev;
}

// ---- the examples ---------------------------------------------------------------------------------

Frame borderFrame() {
    Frame f(32, "#" + std::string(30, '.') + "#");
    f[0] = f[31] = std::string(32, '#');
    return f;
}

void hello(PocketStation& dev) {
    Frame want = borderFrame();
    want[13] = "#.....#.#.###.#...#...###......#";
    want[14] = "#.....#.#.#...#...#...#.#......#";
    want[15] = "#.....###.###.#...#...#.#......#";
    want[16] = "#.....#.#.#...#...#...#.#......#";
    want[17] = "#.....#.#.###.###.###.###......#";
    check(dev.lcdEnabled(), "hello: LCD enabled");
    check(sameFrame("hello", lcd(dev), want), "hello: LCD shows the border and HELLO");
}

void buttons(PocketStation& dev) {
    // Box corners by INT_INPUT bit: Fire, Right, Left, Down, Up. A box is outlined, and filled
    // while its button is held.
    const int bx[5] = {12, 21, 3, 12, 12}, by[5] = {12, 12, 12, 21, 3};
    const char* names[5] = {"Fire", "Right", "Left", "Down", "Up"};
    const auto expected = [&](uint32_t mask) {
        Frame f(32, std::string(32, '.'));
        for (int b = 0; b < 5; b++) {
            for (int y = 0; y < 8; y++) {
                for (int x = 0; x < 8; x++) {
                    const bool edge = y == 0 || y == 7 || x == 0 || x == 7;
                    if (edge || (mask & (1u << b))) f[by[b] + y][bx[b] + x] = '#';
                }
            }
        }
        return f;
    };
    const Frame idle = lcd(dev);
    check(sameFrame("buttons, none held", idle, expected(0)), "buttons: all boxes hollow at rest");
    std::vector<uint32_t> masks = {1u << 4, 1u << 3, 1u << 2, 1u << 1, 1u << 0, (1u << 4) | (1u << 0), 0};
    for (uint32_t m : masks) {
        dev.setButtons(m);
        dev.runCycles(kSecond / 20);
        std::string what = "buttons: held {";
        for (int b = 0; b < 5; b++) {
            if (m & (1u << b)) what += std::string(" ") + names[b];
        }
        what += " } fills exactly those boxes";
        check(sameFrame(what.c_str(), lcd(dev), expected(m)), what.c_str());
    }
    dev.setButtons(1u << 4);
    dev.runCycles(kSecond / 20);
    check(lcd(dev) != idle, "buttons: pressing Up changes the LCD");
}

// The first PocketStation executable in the card directory (the first one in the menu).
int appBlock(const std::vector<uint8_t>& card) {
    for (int n = 1; n < 16; n++) {
        const uint8_t* f = card.data() + n * 128;
        if (f[0] == 0x51 && f[0x0A + 6] == 'P') return n;
    }
    return -1;
}

std::vector<uint8_t> request(uint8_t seq, uint8_t salt) {
    std::vector<uint8_t> d = {'P', 'S', '1', '>', seq};
    for (int i = 5; i < 128; i++) d.push_back(uint8_t(i * 7 + salt));
    return d;
}

std::vector<uint8_t> expectedReply(const std::vector<uint8_t>& req) {
    std::vector<uint8_t> d = {'P', 'S', 'K', '<', req[4]};
    for (int i = 5; i < 128; i++) d.push_back(req[i] ^ 0x5A);
    return d;
}

void exchange(PocketStation& dev, const std::vector<uint8_t>& card, bool openpsk) {
    const int block = appBlock(card);
    check(block > 0, "exchange: the card holds a PocketStation executable");
    if (block <= 0) return;
    const int inbox = block * 64 + 62, outbox = block * 64 + 63;

    check(readSector(dev, outbox) == std::vector<uint8_t>(128, 0), "exchange: outbox empty before any request");

    std::vector<uint8_t> last;
    for (uint8_t seq : {uint8_t(1), uint8_t(2)}) {
        const auto req = request(seq, uint8_t(seq * 31));
        const std::string n = std::to_string(seq);
        check(writeSector(dev, inbox, req), ("exchange: request " + n + " written (57h ends in 47h)").c_str());
        dev.runCycles(kSecond / 4);
        last = readSector(dev, outbox);
        check(!last.empty(), ("exchange: reply " + n + " read back (52h, good checksum, 47h)").c_str());
        check(last == expectedReply(req), ("exchange: reply " + n + " is the app's answer to request " + n).c_str());
    }
    Frame want = borderFrame();
    want[16] = "###............................#";
    check(sameFrame("exchange", lcd(dev), want), "exchange: LCD counts two answered requests");

    // FUNC 80h through command 5Bh: 81 5B 80, then LEN1 (0), LEN2, the data, FFh.
    std::vector<uint8_t> c = {0x81, 0x5B, 0x80, 0x00, 0x00};
    c.resize(c.size() + 128 + 1, 0x00);
    const Reply r = command(dev, c);
    const bool ok = r.bytes[2] == 0xFF && r.bytes[3] == 0x00 && r.bytes[4] == 0x80 &&
                    std::vector<uint8_t>(r.bytes.begin() + 5, r.bytes.begin() + 133) == last &&
                    r.bytes[133] == 0xFF;
    if (!openpsk) {
        check(ok, "exchange: FUNC 80h (5Bh) returns the last reply");
        return;
    }
    // OpenPSK resolves only the kernel's own FUNC 00h (func_lookup in openpsk/com.c), so this
    // fails until applications' function tables are routed. An unexpected pass is a failure, so
    // the expectation gets updated when that lands.
    std::printf("%s exchange: FUNC 80h (5Bh) returns the last reply\n", ok ? "XPASS" : "XFAIL");
    if (ok) failures++;
}

// What the exit example shows, see exit.c, once it ran for a second.
Frame exitFrame(int cameBack) {
    Frame f(32, std::string(32, '.'));
    f[4][4] = '#';  // CPSR = 10h
    f[8][1] = '#';  // dir_index = 2
    f[12] = std::string(32, '#');
    f[14].replace(0, cameBack, cameBack, '#');
    return f;
}

bool exitRuns(PocketStation& dev, int cameBack) { return sameFrame("exit", lcd(dev), exitFrame(cameBack)); }

// Taps a button, and gives the menu, or the app, a second.
void tap(PocketStation& dev, const char* button) {
    step(dev, button);
    step(dev, "w1");
}

bool menuRuns(PocketStation& dev) {
    const uint8_t* dirIndex = dev.wramData() + 0xD0;  // the running file, 0 for the menu
    if (dirIndex[0] == 0 && dirIndex[1] == 0) return true;
    std::printf("  0D0h: %02X%02Xh\n", dirIndex[1], dirIndex[0]);
    return false;
}

void exitApp(PocketStation& dev) {
    check(dev.lcdEnabled() && exitRuns(dev, 0), "exit: started from the menu, each row as in exit.c");

    // Docked, with the link on, DoExecute does nothing. The PS1 uses the card meanwhile.
    const auto ram = [&dev] { return std::vector<uint8_t>(dev.wramData() + 0x200, dev.wramData() + 0x700); };
    const auto before = ram();
    step(dev, "dock");
    tap(dev, "F");
    check(exitRuns(dev, 1), "exit: Fire while docked, the app is still running");
    const int sector = 15 * 64;
    const auto data = request(1, 0);
    check(writeSector(dev, sector, data) && readSector(dev, sector) == data,
          "exit: docked, a sector written and read back");
    check(ram() == before, "exit: docked, the kernel left the app's RAM alone");
    step(dev, "undock");

    int rounds = 0;
    for (; rounds < 12; rounds++) {
        tap(dev, "F");
        if (!menuRuns(dev)) break;
        tap(dev, "F");
        if (!exitRuns(dev, 0)) break;
    }
    std::printf("  %d times to the menu and back\n", rounds);
    check(rounds == 12, "exit: Fire goes to the menu, and Fire there starts this file again, 12 times");

    std::printf("back to the menu, then Right and Fire start buttons\n");
    tap(dev, "F");
    tap(dev, "R");
    tap(dev, "F");
    buttons(dev);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr,
                     "usage: %s hello|buttons|exchange|exit|nav <kernel.bin> <card.mcd> [--openpsk] [--frames DIR]\n"
                     "       [steps...]\n"
                     "  the device boots undocked, runs the steps (a walk through the kernel's menu), then the\n"
                     "  checks; nav only runs the steps; --openpsk expects what OpenPSK does not do yet to fail\n",
                     argv[0]);
        return 2;
    }
    const std::string test = argv[1];
    const auto kernel = readFile(argv[2]);
    const auto card = readFile(argv[3]);
    if (kernel.size() != 16384 || card.size() != 128 * 1024) {
        std::fprintf(stderr, "expected a 16 KiB kernel and a 128 KiB card, got %zu and %zu bytes\n", kernel.size(),
                     card.size());
        return 2;
    }
    std::string frames;
    std::vector<std::string> steps;
    bool openpsk = false;
    for (int a = 4; a < argc; a++) {
        if (std::string(argv[a]) == "--frames" && a + 1 < argc) {
            frames = argv[++a];
        } else if (std::string(argv[a]) == "--openpsk") {
            openpsk = true;
        } else {
            steps.push_back(argv[a]);
        }
    }
    PocketStation* dev = boot(kernel, card);
    saveFrame(*dev, frames, "boot");
    for (const auto& s : steps) {
        if (!step(*dev, s)) return 2;
        saveFrame(*dev, frames, s);
    }
    if (test == "nav") {
        for (const auto& row : lcd(*dev)) std::printf("%s\n", row.c_str());
        return 0;
    } else if (test == "hello") {
        hello(*dev);
    } else if (test == "buttons") {
        buttons(*dev);
    } else if (test == "exchange") {
        exchange(*dev, card, openpsk);
    } else if (test == "exit") {
        exitApp(*dev);
    } else {
        std::fprintf(stderr, "unknown example %s\n", test.c_str());
        return 2;
    }
    std::printf("%s: %d failing check(s)\n", test.c_str(), failures);
    return failures ? 1 : 0;
}
