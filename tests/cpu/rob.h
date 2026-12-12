// Shared by the CPU tests. The CPU keeps its state private and has no test hooks. An explicit instantiation may
// name a private member, so this reaches the few it needs without editing the core.
#pragma once

#include "cpu.h"

template <typename Tag, typename Tag::type M>
struct Rob {
    friend typename Tag::type get(Tag) { return M; }
};
#define ROB(Tag, T, member)                \
    struct Tag {                           \
        using type = T CPU::*;             \
        friend type get(Tag);              \
    };                                     \
    template struct Rob<Tag, &CPU::member>;
using Regs = std::array<u32, 16>;
using Callback = void (CPU::*)(u32);
using ArmLut = std::array<Callback, 4096>;
using ThumbLut = std::array<Callback, 256>;
ROB(RegsTag, Regs, registers)
ROB(ReadTag, uintptr_t*, readTable)
ROB(WriteTag, uintptr_t*, writeTable)
ROB(ArmTag, ArmLut, ARM_LUT)
ROB(ThumbTag, ThumbLut, Thumb_LUT)
