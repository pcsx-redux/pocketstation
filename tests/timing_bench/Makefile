# Runs mentalfoundry/Pokket's pk_timing_bench app (a PocketStation .mcs) on this core and prints
# its WRAM result block next to the real-unit values of their VERIFICATION.md.
#   make -C tests/timing_bench check PSEMU_TEST_BIOS=/path/to/kernel.bin BENCH_MCS=/path/to/pk_timing_bench.mcs
CORE     := ../..
PROGRAMS := bench
include $(CORE)/mk/host.mk

all: build/bench$(EXE)

check: build/bench$(EXE)
	$(call run,build/bench) $(PSEMU_TEST_BIOS) $(BENCH_MCS)
