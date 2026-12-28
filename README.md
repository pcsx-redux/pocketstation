# PocketStation

Emulation of the Sony PocketStation (SCPH-4000): an ARM7TDMI-based memory-card
peripheral with a 32x32 mono LCD, RTC, IR, and a serial link to the PSX over the
memory-card slot. PCSX-Redux uses it as a submodule under `src/pocketstation`.

## Origin and credit

The ARM7TDMI core, memory map, I/O registers and LCD are based on
**PocketBoyAdvance** by wheremyfoodat (https://github.com/wheremyfoodat), who
donated it to PCSX-Redux under GPL-2.0-or-later. Huge thanks for writing a clean ARM7TDMI core and
PocketStation I/O map and for making it available.

What changed since the donation:

- Dropped the standalone Qt front-end; the host draws the LCD.
- Took the COM link register model (the /SEL level, the per-byte /ACK, the
  COM_STAT2 events behind INT_COM) from mentalfoundry's
  [Pokket](https://github.com/mentalfoundry/Pokket) core, MIT, Copyright (c)
  2026 Darien Liu. Its bus-level tests run here, see `tests/pokket/`.
- Restructured into a flat module that drops into the normal Redux build.
- Replaced the boot scaffolding (a patched kernel byte, hardcoded interrupt
  cadences) with timer, RTC, clock and COM modeling, so the retail kernel runs
  unpatched. The register and SWI reference is `docs/pocketstation.md` in
  psx-spx.

## Layout

- `pocketstation.{h,cc}` - the device: kernel/flash injection, cycle catch-up,
  card link, savestates (`saveState()`/`loadState()`, format in `state.h`).
  `tests/savestate/` checks the round trip on OpenPSK.
- `cpu.{h,cc}` + `cpu/` - ARM7TDMI core and the ARM/Thumb instruction tables.
- `bus.{h,cc}` - memory map, FLASH banking, I/O registers, interrupts.
- `lcd.{h,cc}` - 32x32 1bpp framebuffer.
- `io.h`, `timer.h`, `types.h` - register map, timers, helpers.
- `openpsk/` - OpenPSK, a minimal open-source kernel that can stand in for the
  retail `kernel.bin`, the way OpenBIOS stands in for the PS1 BIOS.
  `tests/openpsk/` checks its flash-write SWIs against the retail behaviour.
- `examples/` - small PocketStation applications (LCD, buttons, card exchange with
  a PS1), each a memory card file, with headless checks: `make -C examples check`.

- `mk/` - what the Makefiles share, including how they find the compilers on Windows.

## Building

PCSX-Redux builds the core itself. What follows builds the OpenPSK kernel, the
examples and the tests, on their own.

It takes GNU make, a C++20 compiler for the host, and a gcc targeting
`arm-none-eabi` for the code which runs on the PocketStation. No C library is
needed on the Arm side.

### Linux

Debian derivatives:

```bash
sudo apt-get install -y build-essential git gcc-arm-none-eabi
```

Arch derivatives:

```bash
sudo pacman -S --needed base-devel git arm-none-eabi-gcc
```

### MacOS

With the Xcode command line tools installed, using [Homebrew](https://brew.sh/):

```bash
brew install arm-none-eabi-gcc
```

### Windows

Everything runs from a regular Command Prompt or PowerShell window. No Unix
tools are involved, and there is no need for a Visual Studio developer prompt:
the Makefiles find the latest installed Visual Studio by themselves.

- Visual Studio, or its Build Tools, with the "Desktop development with C++"
  workload.
- git and GNU make:

```cmd
winget install Git.Git ezwinports.make
```

- [Arm's toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads),
  the `arm-none-eabi` one. Its installer needs an administrator prompt:

```cmd
winget install Arm.GnuArmEmbeddedToolchain
```

The current installer does not add the compiler to `PATH`. The Makefiles look
for it in `C:\Program Files\Arm` as well, so this is fine. If it is installed
somewhere else, add its `bin` folder to `PATH`.

Open a new prompt after installing any of these.

### Getting the code and building the kernel

```bash
git clone https://github.com/pcsx-redux/pocketstation.git
cd pocketstation
make -C openpsk
```

This creates `openpsk/openpsk.bin`, the 16 KiB kernel image.

clangd works in a fresh clone, for both sides: `compile_flags.txt` and `.clangd` have the flags. It needs neither the
Arm toolchain nor a build. The `.inl` files are the middle of a class, for `cpu.h` to include, and mean nothing to it on
their own.

### Running the tests

The commands are the same on all systems, and each one builds what it needs
first. Adding `-j8` or so makes that quicker.

| Command | What it checks | A pass ends with |
|---|---|---|
| `make -C tests/cpu check` | misaligned loads | `0 failing case(s)` |
| `make -C tests/cpu check-hw-edge` | CPU and interrupt edge cases, one of them an expected failure (`XFAIL`) | `0 failing case(s)` |
| `make -C tests/openpsk check` | OpenPSK's flash-write SWIs and card commands | `ALL PASSED`, once per program |
| `make -C tests/savestate check` | the savestate round trip | `0 failing check(s)` |
| `make -C examples check` | the examples, on the core | `0 failing check(s)`, once per example |

A failure makes `make` stop with an error.

`make -C tests/pokket check PSEMU_TEST_BIOS=/path/to/kernel.bin` needs a dump of
the retail kernel. It runs with OpenPSK too, by giving it `../../openpsk/openpsk.bin`,
but then three of its cases fail: its last line is
`SUMMARY bu_test pass=11 fail=3 not-portable=4`.

`make clean`, with the same `-C`, removes what was built in that directory.

### Options

- `CXX=clang++` picks another host compiler. `tests/pokket` has C code too, and
  uses `CC` for it.
- `PREFIX=arm-none-eabi` is the start of the Arm tools' names. It can include a
  path, with forward slashes and no spaces.
- `KERNEL=/path/to/kernel.bin` runs `tests/openpsk` or `tests/savestate` on
  another kernel.

## License

GPL-2.0-or-later, see `LICENSE`. `termcolor.h` is BSD-3-Clause, see
`LICENSE.termcolor`.
