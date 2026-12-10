// Build a 128 KiB memory card image holding PocketStation executables.
//   mkmcd out.mcd NAME file.bin [NAME file.bin ...]
// Each file.bin is a raw executable (title sector first), a multiple of 8 KiB. NAME is the
// directory filename; for a PocketStation executable its 7th character must be 'P'.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

constexpr size_t kBlock = 0x2000;
constexpr size_t kFrame = 0x80;

void checksum(uint8_t* frame) {
    uint8_t x = 0;
    for (size_t i = 0; i < kFrame - 1; i++) x ^= frame[i];
    frame[kFrame - 1] = x;
}

void put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = uint8_t(v >> (8 * i));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4 || (argc - 2) % 2 != 0) {
        std::fprintf(stderr, "usage: %s out.mcd NAME file.bin [NAME file.bin ...]\n", argv[0]);
        return 2;
    }
    std::vector<uint8_t> card(16 * kBlock, 0);
    uint8_t* dir = card.data();

    std::memcpy(dir, "MC", 2);
    checksum(dir);
    for (int n = 1; n < 16; n++) {
        uint8_t* f = dir + n * kFrame;
        put32(f, 0xA0);
        f[8] = f[9] = 0xFF;
        checksum(f);
    }
    for (int n = 16; n < 36; n++) {  // broken sector list: none
        uint8_t* f = dir + n * kFrame;
        put32(f, 0xFFFFFFFF);
        checksum(f);
    }
    std::memset(dir + 36 * kFrame, 0xFF, 27 * kFrame);  // replacement data and unused frames
    std::memcpy(dir + 63 * kFrame, dir, kFrame);         // write test frame

    int next = 1;
    for (int a = 2; a < argc; a += 2) {
        const char* name = argv[a];
        std::ifstream in(argv[a + 1], std::ios::binary);
        std::vector<uint8_t> data{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        if (!in.good() && !in.eof()) {
            std::fprintf(stderr, "%s: cannot read\n", argv[a + 1]);
            return 1;
        }
        const size_t blocks = data.size() / kBlock;
        if (data.empty() || data.size() % kBlock != 0) {
            std::fprintf(stderr, "%s: %zu bytes, not a multiple of 8 KiB\n", argv[a + 1], data.size());
            return 1;
        }
        if (std::strlen(name) > 20) {
            std::fprintf(stderr, "%s: filename longer than 20 characters\n", name);
            return 1;
        }
        if (next + blocks > 16) {
            std::fprintf(stderr, "%s: card full\n", argv[a + 1]);
            return 1;
        }
        for (size_t b = 0; b < blocks; b++) {
            const int block = next + int(b);
            uint8_t* f = dir + block * kFrame;
            std::memset(f, 0, kFrame);
            put32(f, blocks == 1 ? 0x51 : b == 0 ? 0x51 : b + 1 == blocks ? 0x53 : 0x52);
            if (b == 0) {
                put32(f + 4, uint32_t(blocks * kBlock));
                std::memcpy(f + 0x0A, name, std::strlen(name));
            }
            const int link = b + 1 < blocks ? block : 0xFFFF;  // next block number minus one
            f[8] = uint8_t(link);
            f[9] = uint8_t(link >> 8);
            checksum(f);
            std::memcpy(card.data() + block * kBlock, data.data() + b * kBlock, kBlock);
        }
        next += int(blocks);
    }

    std::ofstream out(argv[1], std::ios::binary);
    out.write(reinterpret_cast<const char*>(card.data()), card.size());
    if (!out) {
        std::fprintf(stderr, "%s: cannot write\n", argv[1]);
        return 1;
    }
    return 0;
}
