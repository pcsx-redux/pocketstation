// Red tests for hardware behaviours measured by mentalfoundry/Pokket pk_timing_bench (VERIFICATION.md, MIT); written independently.
//   make -C tests/cpu check-hw-edge   (cases the core does not model yet run as expected failures)
#include <cstdio>
#include <cstring>

#include "../../io.h"
#include "cpu.h"
#include "isolate.h"
#include "lcd.h"
#include "rob.h"

using SetModeFn = void(CPUModes);
ROB(CpsrTag, PSR, cpsr)
ROB(SpsrTag, PSR, spsr)
ROB(SetModeTag, SetModeFn, setMode)
#undef ROB

namespace {

struct Rig {
    LCD lcd;
    Bus bus{lcd};
    CPU cpu{bus};
    Rig() {
        cpu.reset();
        // Page 0 (0x000-0x7FF) as plain RAM for the test data.
        (cpu.*get(ReadTag{}))[0] = (uintptr_t)bus.wram.data();
        (cpu.*get(WriteTag{}))[0] = (uintptr_t)bus.wram.data();
        bus.wram.fill(0);
    }
    void put32(u32 a, u32 v) { std::memcpy(&bus.wram[a], &v, 4); }
    void thumb(u16 i) { (cpu.*(cpu.*get(ThumbTag{}))[i >> 8])(i); }
    void arm(u32 i) { (cpu.*(cpu.*get(ArmTag{}))[((i >> 4) & 0xF) | ((i >> 16) & 0xFF0)])(i); }
    u32& r(int n) { return (cpu.*get(RegsTag{}))[n]; }
    PSR& cpsr() { return cpu.*get(CpsrTag{}); }
    PSR& spsr() { return cpu.*get(SpsrTag{}); }
    void mode(CPUModes m) { (cpu.*get(SetModeTag{}))(m); }
    // User sp/lr = 0x1111/0x2222, then SVC with its own sp/lr = 0x3333/0x4444.
    void userAndSvc() {
        mode(System);
        r(13) = 0x1111;
        r(14) = 0x2222;
        mode(SVC);
        r(13) = 0x3333;
        r(14) = 0x4444;
    }
    u32 get32(u32 a) {
        u32 v;
        std::memcpy(&v, &bus.wram[a], 4);
        return v;
    }
};

int failures = 0;

bool expect(const char* what, u32 got, u32 want) {
    std::printf("  %-34s got %08X want %08X  %s\n", what, got, want, got == want ? "ok" : "FAIL");
    return got == want;
}

// Each case runs in a child, so a Helpers::panic in one does not hide the others. An expected
// failure prints XFAIL and does not count; if it passes it prints XPASS and counts, so the
// marker is removed once the core models the case.
void run(const char* name, bool (*fn)(), bool expectFail = false) {
    const bool pass = passesIsolated(fn);
    const char* verdict = expectFail ? (pass ? "XPASS" : "XFAIL") : (pass ? "PASS" : "FAIL");
    std::printf("%s %s\n", verdict, name);
    if (pass == expectFail) failures++;
}

// Screen 13 modes 6/7: after the CLK_STOP store the CPU keeps running for a few cycles (the next
// instruction starts while fewer than 3 cycles have passed since the store). Hardware: two 1-cycle
// MOVs after the store both execute before the stop.
bool clkStopDelay() {
    Rig t;
    t.put32(0, 0xE3A01001);  // MOV r1,#1
    t.put32(4, 0xE3A02002);  // MOV r2,#2
    t.bus.write32Slow(0x0B000004, 1);  // the CLK_STOP store's effect
    for (int i = 0; i < 2; i++) t.cpu.step();
    bool ok = expect("r1 after 1st post-store MOV", t.r(1), 1);
    ok &= expect("r2 after 2nd post-store MOV", t.r(2), 2);
    return ok;
}

// Screen 29 probes 6-D: a misaligned write to R15 keeps bit 1 in ARM state (GBATEK says forced
// aligned; hardware does not). BX r0 with r0=0x102 then has R15 = target + 8.
bool bxKeepsBit1() {
    Rig t;
    t.r(0) = 0x102;
    t.arm(0xE12FFF10);  // BX r0
    return expect("R15 after ARM BX 0x102", t.r(15), 0x10A);
}

// Screen 26: LDM with an empty register list does not fault on hardware (loads R15, base +0x40).
// Not modelled yet: the core panics, so the child dies. Expected failure.
bool emptyList() {
    Rig t;
    t.r(0) = 0x200;
    t.arm(0xE8900000);  // LDMIA r0,{}
    return expect("base after LDMIA r0,{}", t.r(0), 0x240);
}

// The stop takes effect once 3 cycles have elapsed, not never.
bool clkStopHalts() {
    Rig t;
    for (int i = 0; i < 8; i++) t.put32(i * 4, 0xE3A01001);  // MOV r1,#1
    t.bus.write32Slow(0x0B000004, 1);
    bool ok = expect("halted before any step", t.bus.halted, 0);
    for (int i = 0; i < 8 && !t.bus.halted; i++) t.cpu.step();
    ok &= expect("halted after the window", t.bus.halted, 1);
    ok &= expect("stopped short of the end", t.r(15) < 0x28, 1);
    return ok;
}

// Same misaligned-target rule through MOV PC and LDR PC.
bool movPcKeepsBit1() {
    Rig t;
    t.r(0) = 0x102;
    t.arm(0xE1A0F000);  // MOV pc,r0
    return expect("R15 after ARM MOV pc,0x102", t.r(15), 0x10A);
}

bool ldrPcKeepsBit1() {
    Rig t;
    t.r(0) = 0x200;
    t.put32(0x200, 0x102);
    t.arm(0xE590F000);  // LDR pc,[r0]
    return expect("R15 after ARM LDR pc,[0x102]", t.r(15), 0x10A);
}

// Undefined instruction exception: vector 4, mode UND, LR = next instruction, IRQs off.
bool undefinedArm() {
    Rig t;
    t.r(15) = 0x108;  // the instruction is at 0x100
    t.arm(0xE7F000F0);
    bool ok = expect("R15 at vector 4 + 8", t.r(15), 0x0C);
    ok &= expect("mode UND", t.cpsr().mode, 0x1B);
    ok &= expect("LR = next instruction", t.r(14), 0x104);
    ok &= expect("SPSR_und = old CPSR", t.spsr().raw, 0x5F);
    ok &= expect("IRQs disabled", t.cpsr().irqDisable, 1);
    return ok;
}

// Masking a source drops its held request.
bool maskClearsHeldButton() {
    Rig t;
    t.bus.irqMask = 1;
    t.bus.requestInterrupt(0);
    bool ok = expect("latch after press", t.bus.irqLatch & 1, 1);
    t.bus.write32Slow(IO::INT_MASK_CLR, 1);
    ok &= expect("latch after INT_MASK_CLR", t.bus.irqLatch & 1, 0);
    t.bus.irqMask = 0x80;
    t.bus.irqLatch = 0x80;  // a timer expiry: not a button, left alone
    t.bus.write32Slow(IO::INT_MASK_CLR, 0x80);
    ok &= expect("non-button latch after INT_MASK_CLR", t.bus.irqLatch & 0x80, 0x80);
    return ok;
}

// Releasing a button drops its request without an acknowledge.
bool releaseClearsRequest() {
    Rig t;
    t.bus.irqMask = 1;
    t.bus.requestInterrupt(0);
    t.bus.releaseInterrupt(0);
    bool ok = expect("level after release", t.bus.irqFlags & 1, 0);
    ok &= expect("latch after release", t.bus.irqLatch & 1, 0);
    return ok;
}

// Only an enabled flash bank answers at the virtual bank in its F_BANK_VAL.
bool disabledBankMapsNowhere() {
    Rig t;
    t.bus.reset();
    t.bus.flash.data[1 * 0x2000] = 0x11;
    t.bus.flash.data[5 * 0x2000] = 0x55;
    t.bus.write32Slow(0x06000100 + 1 * 4, 0);
    t.bus.write32Slow(0x06000100 + 5 * 4, 0);
    t.bus.write32Slow(IO::F_BANK_FLG, 1 << 1);
    const auto page = reinterpret_cast<const u8*>(t.bus.readTable[0x02000000 >> 11]);
    return expect("virtual bank 0 is mapped", page != nullptr, 1) && expect("its first byte", *page, 0x11);
}

// STM(2): with the S bit the user-bank r8-r14 are stored whatever the current mode. The retail
// kernel saves a task's context with STMIA r0!,{sp,lr}^ from SVC.
bool stmUserBank() {
    Rig t;
    t.userAndSvc();
    t.r(0) = 0x100;
    t.arm(0xE8E06000);  // STMIA r0!,{sp,lr}^
    bool ok = expect("stored sp is the user one", t.get32(0x100), 0x1111);
    ok &= expect("stored lr is the user one", t.get32(0x104), 0x2222);
    ok &= expect("r0 advanced by 8", t.r(0), 0x108);
    ok &= expect("still in SVC", t.cpsr().mode, SVC);
    ok &= expect("SVC sp untouched", t.r(13), 0x3333);
    ok &= expect("SVC lr untouched", t.r(14), 0x4444);
    t.mode(System);
    ok &= expect("user sp untouched", t.r(13), 0x1111);
    ok &= expect("user lr untouched", t.r(14), 0x2222);
    return ok;
}

// Writeback with S set is UNPREDICTABLE; the core takes the base from, and writes it back to,
// the current mode's bank, so a banked base (SVC sp) moves and the user sp does not.
bool stmUserBankBankedBase() {
    Rig t;
    t.userAndSvc();
    t.r(13) = 0x200;
    t.r(1) = 0x5555;
    t.arm(0xE96D4002);  // STMDB sp!,{r1,lr}^
    bool ok = expect("stored r1", t.get32(0x1F8), 0x5555);
    ok &= expect("stored lr is the user one", t.get32(0x1FC), 0x2222);
    ok &= expect("SVC sp written back", t.r(13), 0x1F8);
    t.mode(System);
    ok &= expect("user sp untouched", t.r(13), 0x1111);
    return ok;
}

// LDM(2): with the S bit and no r15 in the list the loads go to the user bank only.
bool ldmUserBank() {
    Rig t;
    t.userAndSvc();
    t.r(0) = 0x100;
    t.put32(0x100, 0xAAAA);
    t.put32(0x104, 0xBBBB);
    t.arm(0xE8D06000);  // LDMIA r0,{sp,lr}^
    bool ok = expect("r0 not written back", t.r(0), 0x100);
    ok &= expect("still in SVC", t.cpsr().mode, SVC);
    ok &= expect("SVC sp untouched", t.r(13), 0x3333);
    ok &= expect("SVC lr untouched", t.r(14), 0x4444);
    t.mode(System);
    ok &= expect("user sp loaded", t.r(13), 0xAAAA);
    ok &= expect("user lr loaded", t.r(14), 0xBBBB);
    return ok;
}

// LDM(3): with r15 in the list the registers load in the current mode and CPSR <- SPSR.
bool ldmExceptionReturn() {
    Rig t;
    t.userAndSvc();
    t.spsr().raw = 0x10;  // return to User
    t.r(0) = 0x100;
    t.put32(0x100, 0x7777);
    t.put32(0x104, 0x200);
    t.arm(0xE8D08002);  // LDMIA r0,{r1,pc}^
    bool ok = expect("mode from SPSR", t.cpsr().mode, User);
    ok &= expect("r1 loaded", t.r(1), 0x7777);
    ok &= expect("pc loaded + 8", t.r(15), 0x208);
    ok &= expect("user sp intact", t.r(13), 0x1111);
    return ok;
}

// Each exception mode has its own SPSR: re-entering FIQ must bring back FIQ's, not keep the one
// belonging to the mode being left.
bool fiqSpsrBanked() {
    Rig t;
    t.mode(FIQ);
    t.spsr().raw = 0x1D3;  // FIQ's saved CPSR
    t.mode(SVC);
    t.spsr().raw = 0x10;  // SVC's saved CPSR
    t.mode(FIQ);
    bool ok = expect("FIQ SPSR restored on entry", t.spsr().raw, 0x1D3);
    t.mode(SVC);
    ok &= expect("SVC SPSR survives the round trip", t.spsr().raw, 0x10);
    return ok;
}

// Every mode keeps its own r13/r14 and SPSR, FIQ also its own r8-r12, and the other modes share
// r8-r12 (User and System are one set). Write each, then revisit in another order.
bool bankRoundTrip() {
    Rig t;
    struct M {
        CPUModes mode;
        const char* name;
        bool spsr;
        bool ownLow;  // owns r8-r12
    };
    const M modes[] = {{System, "User/System", false, false}, {FIQ, "FIQ", true, true},   {IRQ, "IRQ", true, false},
                       {SVC, "SVC", true, false},             {ABT, "ABT", true, false}, {UND, "UND", true, false}};
    const int revisit[] = {5, 3, 1, 4, 0, 2};  // UND, SVC, FIQ, ABT, User/System, IRQ
    const u32 sharedLow = 0xA800;
    t.mode(System);
    for (int n = 8; n <= 12; n++) t.r(n) = sharedLow + n;
    for (int k = 0; k < 6; k++) {
        t.mode(modes[k].mode);
        const u32 base = 0x1000 * (k + 1);
        if (modes[k].ownLow) {
            for (int n = 8; n <= 12; n++) t.r(n) = base + n;
        }
        t.r(13) = base + 13;
        t.r(14) = base + 14;
        if (modes[k].spsr) t.spsr().raw = base + 0x100;
    }
    bool ok = true;
    char buf[64];
    for (int k : revisit) {
        const M& m = modes[k];
        const u32 base = 0x1000 * (k + 1);
        t.mode(m.mode);
        for (int n = 8; n <= 12; n++) {
            std::snprintf(buf, sizeof buf, "%s r%d", m.name, n);
            ok &= expect(buf, t.r(n), (m.ownLow ? base : sharedLow) + n);
        }
        std::snprintf(buf, sizeof buf, "%s r13", m.name);
        ok &= expect(buf, t.r(13), base + 13);
        std::snprintf(buf, sizeof buf, "%s r14", m.name);
        ok &= expect(buf, t.r(14), base + 14);
        if (m.spsr) {
            std::snprintf(buf, sizeof buf, "%s spsr", m.name);
            ok &= expect(buf, t.spsr().raw, base + 0x100);
        }
    }
    return ok;
}

}  // namespace

int main(int argc, char** argv) {
    runIsolatedChild(argc, argv);
    run("CLK_STOP runs ~3 cycles after the store", clkStopDelay);
    run("ARM BX keeps bit 1 of a misaligned target", bxKeepsBit1);
    run("LDM with empty rlist does not panic", emptyList, true);
    run("CLK_STOP halts once the window closes", clkStopHalts);
    run("ARM MOV pc keeps bit 1", movPcKeepsBit1);
    run("ARM LDR pc keeps bit 1", ldrPcKeepsBit1);
    run("undefined instruction takes the UND exception", undefinedArm);
    run("INT_MASK_CLR drops a held button request", maskClearsHeldButton);
    run("button release drops its request", releaseClearsRequest);
    run("a disabled flash bank maps nowhere", disabledBankMapsNowhere);
    run("STM^ stores the user bank from SVC", stmUserBank);
    run("STM^ writes back a banked base in the current mode", stmUserBankBankedBase);
    run("LDM^ without pc loads the user bank", ldmUserBank);
    run("LDM^ with pc returns via SPSR", ldmExceptionReturn);
    run("re-entering FIQ restores FIQ's SPSR", fiqSpsrBanked);
    run("every mode keeps its own banked registers and SPSR", bankRoundTrip);
    std::printf("%d failing case(s)\n", failures);
    return failures ? 1 : 0;
}
