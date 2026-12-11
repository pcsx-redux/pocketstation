# PocketStation examples: each one is a memory card file the kernel launches from its menu.
#   make -C examples           build the .bin files, one .mcd per example, and the test launcher
#   make -C examples check     run each example headless on the core and check what it does
# Needs an arm-none-eabi toolchain and a host C++ compiler.

PREFIX   ?= arm-none-eabi
CC        = $(PREFIX)-gcc
OBJCOPY   = $(PREFIX)-objcopy
CXX      ?= g++

ARCHFLAGS = -march=armv4t -marm
CFLAGS    = $(ARCHFLAGS) -ffreestanding -nostdlib -fno-builtin -Os -Wall -Wextra -std=c11 \
            -fomit-frame-pointer -I../openpsk -Icommon
LDFLAGS   = $(ARCHFLAGS) -nostdlib -Wl,--build-id=none

EXAMPLES  = hello buttons exchange
B         = build

# Directory filenames: the 7th character 'P' marks a PocketStation executable.
NAME_hello    = BAPSKXP00001
NAME_buttons  = BAPSKXP00002
NAME_exchange = BAPSKXP00003

all: $(foreach e,$(EXAMPLES),$(B)/$(e).bin $(B)/$(e).mcd) $(B)/launcher.bin

# ---- examples -------------------------------------------------------------------------------------

COMMON_OBJS = $(B)/common/crt0.o $(B)/common/psk_header.o
COMMON_DEPS = common/psk_app.h ../openpsk/hardware.h

$(B)/common/crt0.o: common/crt0.S
	@mkdir -p $(@D)
	$(CC) $(ARCHFLAGS) -c $< -o $@

$(B)/common/%.o: common/%.c $(COMMON_DEPS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

define example_rule
$(B)/$(1)/main.o: $(1)/$(1).c $(COMMON_DEPS)
	@mkdir -p $$(@D)
	$$(CC) $$(CFLAGS) -c $$< -o $$@
endef
$(foreach e,$(EXAMPLES),$(eval $(call example_rule,$(e))))

$(B)/%.elf: $(B)/%/main.o $(COMMON_OBJS) common/app.ld
	$(CC) $(LDFLAGS) -T common/app.ld $(COMMON_OBJS) $< -o $@

# One memory card block: the raw file, padded to 8 KiB.
$(B)/%.bin: $(B)/%.elf
	$(OBJCOPY) -O binary $< $@
	@test $$(stat -c%s $@) -le 8192 || { echo "$@: larger than one block"; rm -f $@; exit 1; }
	truncate -s 8192 $@

$(B)/%.mcd: $(B)/%.bin $(B)/mkmcd
	$(B)/mkmcd $@ $(NAME_$*) $<

$(B)/mkmcd: tools/mkmcd.cc
	@mkdir -p $(@D)
	$(CXX) -O2 -std=c++20 -o $@ $<

# ---- test launcher: OpenPSK's objects with an application loader as main ------------------------

OPENPSK_ASM = crt0 swi irq fiq
OPENPSK_C   = swi_handlers syscalls com
LAUNCHER_OBJS = $(foreach o,$(OPENPSK_ASM) $(OPENPSK_C),$(B)/openpsk/$(o).o) \
                $(B)/launcher/launcher.o $(B)/launcher/launch.o

$(B)/openpsk/%.o: ../openpsk/%.S
	@mkdir -p $(@D)
	$(CC) $(ARCHFLAGS) -c $< -o $@

$(B)/openpsk/%.o: ../openpsk/%.c $(wildcard ../openpsk/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/launcher/launcher.o: launcher/launcher.c $(wildcard ../openpsk/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/launcher/launch.o: launcher/launch.S
	@mkdir -p $(@D)
	$(CC) $(ARCHFLAGS) -c $< -o $@

$(B)/launcher.elf: $(LAUNCHER_OBJS) ../openpsk/openpsk.ld
	$(CC) $(LDFLAGS) -T ../openpsk/openpsk.ld $(LAUNCHER_OBJS) -o $@

$(B)/launcher.bin: $(B)/launcher.elf
	$(OBJCOPY) -O binary $< $@
	@test $$(stat -c%s $@) -le 16384 || { echo "$@: larger than the 16 KiB ROM"; rm -f $@; exit 1; }
	truncate -s 16384 $@

# ---- headless checks ------------------------------------------------------------------------------

CORE       := ..
CORE_SRCS  := $(wildcard $(CORE)/*.cc)
CORE_OBJS  := $(patsubst $(CORE)/%.cc,$(B)/host/core_%.o,$(CORE_SRCS))
CORE_DEPS  := $(wildcard $(CORE)/*.h $(CORE)/cpu/*.inl $(CORE)/cpu/*/*.inl)
HOSTFLAGS  := -O2 -std=c++20 -I$(CORE)

$(B)/host/core_%.o: $(CORE)/%.cc $(CORE_DEPS)
	@mkdir -p $(@D)
	$(CXX) $(HOSTFLAGS) -c $< -o $@

$(B)/host/check.o: check/check.cc $(CORE_DEPS)
	@mkdir -p $(@D)
	$(CXX) $(HOSTFLAGS) -c $< -o $@

$(B)/check: $(B)/host/check.o $(CORE_OBJS)
	$(CXX) -o $@ $^

check: $(foreach e,$(EXAMPLES),check-$(e))

define check_rule
check-$(1): $(B)/check $(B)/launcher.bin $(B)/$(1).mcd
	$(B)/check $(1) $(B)/launcher.bin $(B)/$(1).mcd
endef
$(foreach e,$(EXAMPLES),$(eval $(call check_rule,$(e))))

# The same checks on a real kernel, which starts apps from its own menu. Not in CI: the retail
# kernel cannot be distributed. The device boots undocked (a cold boot asks for the date: Fire,
# Up to pick the year, Fire to confirm), Right opens the application menu, Fire starts the app.
# The exchange example is docked once running. Each step's LCD goes to $(FRAMES)/<name>/.
#   make -C examples check-retail KERNEL=/path/to/kernel.bin [FRAMES=dir]
FRAMES       ?= $(B)/retail-frames
MENU_STEPS    = w2 F U F w3 R w1 F w1
STEPS_hello   = $(MENU_STEPS)
STEPS_buttons = $(MENU_STEPS)
STEPS_exchange = $(MENU_STEPS) dock w1

check-retail: $(foreach e,$(EXAMPLES),check-retail-$(e))

define retail_rule
check-retail-$(1): $(B)/check $(B)/$(1).mcd
	@test -n "$$(KERNEL)" || { echo "set KERNEL=/path/to/kernel.bin"; exit 2; }
	rm -rf $$(FRAMES)/$(1) && mkdir -p $$(FRAMES)/$(1)
	$(B)/check $(1) $$(KERNEL) $(B)/$(1).mcd --frames $$(FRAMES)/$(1) $$(STEPS_$(1))
endef
$(foreach e,$(EXAMPLES),$(eval $(call retail_rule,$(e))))

clean:
	rm -rf $(B)

.PHONY: all check check-retail clean $(foreach e,$(EXAMPLES),check-$(e) check-retail-$(e))
.SECONDARY:
