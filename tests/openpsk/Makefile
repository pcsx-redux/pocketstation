# Flash-write SWIs (03h/10h) and card commands 59h/5Dh on OpenPSK (or KERNEL=path/to/kernel.bin).
#   make -C tests/openpsk check
CXX ?= g++
PREFIX ?= arm-none-eabi
CORE := ../..
CORE_SRCS := $(wildcard $(CORE)/*.cc)
CORE_OBJS := $(patsubst $(CORE)/%.cc,build/core_%.o,$(CORE_SRCS))
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++20 -I$(CORE)
KERNEL ?= $(CORE)/openpsk/openpsk.bin

all: build/flash_swi build/stub.bin build/card_cmd

build/core_%.o: $(CORE)/%.cc $(wildcard $(CORE)/*.h $(CORE)/cpu/*.inl $(CORE)/cpu/*/*.inl)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/flash_swi.o: flash_swi.cc $(wildcard $(CORE)/*.h)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/flash_swi: build/flash_swi.o $(CORE_OBJS)
	$(CXX) -o $@ $^

build/card_cmd.o: card_cmd.cc $(wildcard $(CORE)/*.h)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/card_cmd: build/card_cmd.o $(CORE_OBJS)
	$(CXX) -o $@ $^

build/stub.bin: stub.S
	@mkdir -p build
	$(PREFIX)-gcc -march=armv4t -marm -nostdlib -Wl,-Ttext=0x480 -Wl,--build-id=none stub.S -o build/stub.elf
	$(PREFIX)-objcopy -O binary build/stub.elf $@

# FORCE: rebuild OpenPSK every run, so a check never grades a stale kernel image.
$(CORE)/openpsk/openpsk.bin: FORCE
	$(MAKE) -C $(CORE)/openpsk

check: build/flash_swi build/card_cmd build/stub.bin $(KERNEL)
	./build/flash_swi $(KERNEL) build/stub.bin
	./build/card_cmd $(KERNEL)

clean:
	rm -rf build

FORCE:
.PHONY: all check clean FORCE
