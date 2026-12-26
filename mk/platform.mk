# What differs between a Unix shell and Windows' cmd.exe. host.mk and arm.mk include this.

# Keeps `all` the default goal whatever the fragments define.
all:

ifndef PLATFORM_MK
PLATFORM_MK := $(dir $(lastword $(MAKEFILE_LIST)))

# MSYS2 and Cygwin have their own make and a Unix shell. Every other make on Windows gets cmd.exe:
# left alone, it uses whatever sh.exe is on PATH, and behaves differently from one machine to the next.
ifeq ($(OS),Windows_NT)
ifeq (,$(findstring msys,$(MAKE_HOST))$(findstring cygwin,$(MAKE_HOST)))
WINDOWS := 1
SHELL   := cmd.exe
endif
endif

empty :=
space := $(empty) $(empty)

ifdef WINDOWS
EXE     := .exe
native   = $(subst /,\,$(1))
run      = $(call native,$(1))$(EXE)
makedir  = mkdir "$(call native,$(1))"
rmtree   = if exist "$(call native,$(1))" rmdir /s /q "$(call native,$(1))"
rmfiles  = del /q $(call native,$(1)) 2>nul
# $(call tools,arguments): runs windows-tools.cmd, which answers in key=value words with '?' for a space.
# $(call answer,key,words) reads one of them back.
tools    = $(shell cmd.exe /d /c $(call native,$(PLATFORM_MK)windows-tools.cmd) $(1))
answer   = $(subst ?,$(space),$(patsubst $(1)=%,%,$(filter $(1)=%,$(2))))
else
EXE     :=
run      = ./$(1)
makedir  = mkdir -p $(1)
rmtree   = rm -rf $(1)
rmfiles  = rm -f $(1)
endif

# Set unless `clean` is all there is to do, which needs no compiler.
BUILDING := $(filter-out clean,$(or $(MAKECMDGOALS),all))

endif
