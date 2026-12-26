# Savestate round trip on OpenPSK (or KERNEL=path/to/kernel.bin).
#   make -C tests/savestate check
CORE     := ../..
PROGRAMS := roundtrip
KERNEL   ?= $(CORE)/openpsk/openpsk.bin
include $(CORE)/mk/host.mk

all: build/roundtrip$(EXE)

$(CORE)/openpsk/openpsk.bin:
	$(MAKE) -C $(CORE)/openpsk

check: build/roundtrip$(EXE) $(KERNEL)
	$(call run,build/roundtrip) $(KERNEL)
