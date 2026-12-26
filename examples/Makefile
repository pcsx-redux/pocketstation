# PocketStation examples: each one is a memory card file the kernel launches from its menu.
#   make -C examples           build the .bin files, one .mcd per example, and the test launcher
#   make -C examples check     run each example headless on the core and check what it does
# Needs an arm-none-eabi toolchain and a host C++ compiler.

CORE     := ..
HOSTDIR  := build/host
include $(CORE)/mk/host.mk
include $(CORE)/mk/arm.mk

ARCHFLAGS = -march=armv4t -marm
ARMFLAGS  = $(ARCHFLAGS) -ffreestanding -nostdlib -fno-builtin -Os -Wall -Wextra -std=c11 \
            -fomit-frame-pointer -I../openpsk -Icommon
LDFLAGS   = $(ARCHFLAGS) -nostdlib -Wl,--build-id=none

EXAMPLES  = hello buttons exchange
B         = build

# Directory filenames: the 7th character 'P' marks a PocketStation executable.
NAME_hello    = BAPSKXP00001
NAME_buttons  = BAPSKXP00002
NAME_exchange = BAPSKXP00003

all: $(foreach e,$(EXAMPLES),$(B)/$(e).bin $(B)/$(e).mcd) $(B)/launcher.bin

SUBDIRS = $(B)/common $(B)/openpsk $(B)/launcher $(EXAMPLES:%=$(B)/%)

$(B) $(SUBDIRS):
	$(call makedir,$@)

$(SUBDIRS) $(HOSTDIR): | $(B)

# ---- examples -------------------------------------------------------------------------------------

COMMON_OBJS = $(B)/common/crt0.o $(B)/common/psk_header.o
COMMON_DEPS = common/psk_app.h ../openpsk/hardware.h

$(B)/common/crt0.o: common/crt0.S | $(B)/common
	$(ARM_CC) $(ARCHFLAGS) -c $< -o $@

$(B)/common/%.o: common/%.c $(COMMON_DEPS) | $(B)/common
	$(ARM_CC) $(ARMFLAGS) -c $< -o $@

define example_rule
$(B)/$(1)/main.o: $(1)/$(1).c $(COMMON_DEPS) | $(B)/$(1)
	$$(ARM_CC) $$(ARMFLAGS) -c $$< -o $$@
endef
$(foreach e,$(EXAMPLES),$(eval $(call example_rule,$(e))))

$(B)/%.elf: $(B)/%/main.o $(COMMON_OBJS) common/app.ld
	$(ARM_CC) $(LDFLAGS) -T common/app.ld $(COMMON_OBJS) $< -o $@

# One memory card block: the raw file, padded to 8 KiB. app.ld's FLASH region is that long, so a
# larger application does not link.
$(B)/%.bin: $(B)/%.elf
	$(ARM_OBJCOPY) -O binary --gap-fill 0 --pad-to 0x02002000 $< $@

$(B)/%.mcd: $(B)/%.bin $(B)/mkmcd$(EXE)
	$(call run,$(B)/mkmcd) $@ $(NAME_$*) $<

$(HOSTDIR)/mkmcd$(O): tools/mkmcd.cc | $(HOSTDIR)
	$(compile_cxx)

$(B)/mkmcd$(EXE): $(HOSTDIR)/mkmcd$(O)
	$(link)

# ---- test launcher: OpenPSK's objects with an application loader as main ------------------------

OPENPSK_ASM = crt0 swi irq fiq
OPENPSK_C   = swi_handlers syscalls com
LAUNCHER_OBJS = $(foreach o,$(OPENPSK_ASM) $(OPENPSK_C),$(B)/openpsk/$(o).o) \
                $(B)/launcher/launcher.o $(B)/launcher/launch.o

$(B)/openpsk/%.o: ../openpsk/%.S | $(B)/openpsk
	$(ARM_CC) $(ARCHFLAGS) -c $< -o $@

$(B)/openpsk/%.o: ../openpsk/%.c $(wildcard ../openpsk/*.h) | $(B)/openpsk
	$(ARM_CC) $(ARMFLAGS) -c $< -o $@

$(B)/launcher/launcher.o: launcher/launcher.c $(wildcard ../openpsk/*.h) | $(B)/launcher
	$(ARM_CC) $(ARMFLAGS) -c $< -o $@

$(B)/launcher/launch.o: launcher/launch.S | $(B)/launcher
	$(ARM_CC) $(ARCHFLAGS) -c $< -o $@

$(B)/launcher.elf: $(LAUNCHER_OBJS) ../openpsk/openpsk.ld
	$(ARM_CC) $(LDFLAGS) -T ../openpsk/openpsk.ld $(LAUNCHER_OBJS) -o $@

$(B)/launcher.bin: $(B)/launcher.elf
	$(ARM_OBJCOPY) -O binary --gap-fill 0 --pad-to 0x04004000 $< $@

# ---- headless checks ------------------------------------------------------------------------------

$(HOSTDIR)/check$(O): check/check.cc $(CORE_DEPS) | $(HOSTDIR)
	$(compile_cxx)

$(B)/check$(EXE): $(HOSTDIR)/check$(O) $(CORE_OBJS)
	$(link)

check: $(foreach e,$(EXAMPLES),check-$(e))

define check_rule
check-$(1): $(B)/check$(EXE) $(B)/launcher.bin $(B)/$(1).mcd
	$$(call run,$(B)/check) $(1) $(B)/launcher.bin $(B)/$(1).mcd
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
check-retail-$(1): $(B)/check$(EXE) $(B)/$(1).mcd
	$$(if $$(KERNEL),,$$(error set KERNEL=/path/to/kernel.bin))
	$$(call rmtree,$$(FRAMES)/$(1))
	$$(call makedir,$$(FRAMES)/$(1))
	$$(call run,$(B)/check) $(1) $$(KERNEL) $(B)/$(1).mcd --frames $$(FRAMES)/$(1) $$(STEPS_$(1))
endef
$(foreach e,$(EXAMPLES),$(eval $(call retail_rule,$(e))))

.PHONY: check-retail $(foreach e,$(EXAMPLES),check-$(e) check-retail-$(e))
