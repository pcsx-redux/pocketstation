# Flash-write SWIs (03h/10h) and card commands 59h/5Dh on OpenPSK (or KERNEL=path/to/kernel.bin).
#   make -C tests/openpsk check
#
# To add a test program: write <name>.cc here, taking the kernel's path as its first argument, and
# add <name> to PROGRAMS. `check` then builds it and runs it with $(KERNEL). It fails the check by
# returning non-zero. If it needs more arguments, set them in ARGS_<name>.
CORE     := ../..
PROGRAMS := flash_swi card_cmd card_end
KERNEL   ?= $(CORE)/openpsk/openpsk.bin

ARGS_flash_swi := build/stub.bin

include $(CORE)/mk/host.mk
include $(CORE)/mk/arm.mk

all: $(PROGRAMS:%=build/%$(EXE)) build/stub.bin

build/stub.bin: stub.S | build
	$(ARM_CC) -march=armv4t -marm -nostdlib -Wl,-Ttext=0x480 -Wl,--build-id=none stub.S -o build/stub.elf
	$(ARM_OBJCOPY) -O binary build/stub.elf $@

# FORCE: rebuild OpenPSK every run, so a check never grades a stale kernel image.
$(CORE)/openpsk/openpsk.bin: FORCE
	$(MAKE) -C $(CORE)/openpsk

check: $(PROGRAMS:%=check-%)

$(PROGRAMS:%=check-%): check-%: build/%$(EXE) build/stub.bin $(KERNEL)
	$(call run,build/$*) $(KERNEL) $(ARGS_$*)

FORCE:
.PHONY: FORCE $(PROGRAMS:%=check-%)
