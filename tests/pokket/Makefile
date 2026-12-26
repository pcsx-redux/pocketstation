# Runs mentalfoundry/Pokket's bus-level test suites (MIT, copied unmodified) against this core.
#   make -C tests/pokket check PSEMU_TEST_BIOS=/path/to/kernel.bin
CORE := ../..
include $(CORE)/mk/host.mk

all: build/bu_test$(EXE)

build/psemu_shim$(O): harness.h psemu/psemu.h

build/bu_driver$(O): bu_test.c
build/%$(O): %.c mock_ps1.h psemu/psemu.h override/assert.h harness.h runner.h | build
	$(call compile_c,-Ioverride -I.)

build/bu_test$(EXE): build/bu_driver$(O) build/mock_ps1$(O) build/runner$(O) build/psemu_shim$(O) $(CORE_OBJS)
	$(link)

check: build/bu_test$(EXE)
	$(call run,build/bu_test)
