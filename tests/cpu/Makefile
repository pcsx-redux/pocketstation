# Misaligned-load and hardware edge-case CPU tests (no kernel dump needed).
#   make -C tests/cpu check
#   make -C tests/cpu check-hw-edge
CORE     := ../..
PROGRAMS := misaligned_loads hw_edge
include $(CORE)/mk/host.mk

all: build/misaligned_loads$(EXE)

check: build/misaligned_loads$(EXE)
	$(call run,build/misaligned_loads)

check-hw-edge: build/hw_edge$(EXE)
	$(call run,build/hw_edge)

.PHONY: check-hw-edge
