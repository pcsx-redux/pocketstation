# Host-side programs: the emulation core and whatever drives it, built with $(CXX), or on Windows
# with Visual Studio's cl when CXX is not given. Set before including this:
#   CORE       the root of this repository
#   PROGRAMS   programs to build as build/<name>, each from a <name>.cc next to the Makefile
#   HOSTDIR    where their objects go, `build` by default
include $(dir $(lastword $(MAKEFILE_LIST)))platform.mk

HOSTDIR  ?= build
HOST_CXX := $(CXX)
HOST_CC  := $(CC)

define NO_HOST_CXX
no C++ compiler found.
Install Visual Studio, or its Build Tools, with the "Desktop development with C++" workload:
    winget install Microsoft.VisualStudio.2022.BuildTools --override "--wait --passive --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
or name another compiler, as in: make CXX=clang++
endef

# cl only works in the environment Visual Studio's own prompts set up. Outside of one, ask Visual
# Studio for that environment here, once, and hand it to every command below.
ifdef WINDOWS
ifneq (,$(BUILDING))
ifneq (,$(filter default,$(origin CXX))$(filter cl cl.exe,$(CXX)))
ifdef VCToolsInstallDir
HOST_CXX := cl
else
HOST_FOUND := $(call tools,host)
ifneq (,$(filter cl=%,$(HOST_FOUND)))
HOST_CXX := "$(call answer,cl,$(HOST_FOUND))"
export INCLUDE := $(call answer,include,$(HOST_FOUND))
export LIB     := $(call answer,lib,$(HOST_FOUND))
else ifeq (,$(filter gxx=1,$(HOST_FOUND)))
$(error $(NO_HOST_CXX))
endif
endif
endif
endif
endif

MSVC := $(filter cl clang-cl,$(basename $(notdir $(subst ",,$(HOST_CXX)))))

# $(call compile_cxx,extra flags), $(call compile_c,extra flags) and $(link), for use in recipes.
ifneq (,$(MSVC))
O := .obj
HOST_CC := $(HOST_CXX)
# At -O2, cl takes over three minutes on cpu.cc's instruction handlers.
CXXFLAGS ?= -O1
CFLAGS   ?= -O1
# The core's io.h has the name of a system header, so its directory goes after the system's.
export INCLUDE := $(INCLUDE);$(abspath $(CORE))
compile_cxx = $(HOST_CXX) -nologo $(CXXFLAGS) -std:c++20 -EHsc -utf-8 -DNOMINMAX $(1) -c -TP $< -Fo$@
compile_c   = $(HOST_CC) -nologo $(CFLAGS) -std:c11 -utf-8 $(1) -c -TC $< -Fo$@
link        = $(HOST_CXX) -nologo $^ -Fe$@
else
O := .o
# make's own default is cc, which MinGW does not have.
ifdef WINDOWS
ifeq (default,$(origin CC))
HOST_CC := gcc
endif
endif
CXXFLAGS ?= -O2
CFLAGS   ?= -O2
compile_cxx = $(HOST_CXX) $(CXXFLAGS) -std=c++20 -iquote $(CORE) $(1) -c $< -o $@
compile_c   = $(HOST_CC) $(CFLAGS) -std=c11 $(1) -c $< -o $@
link        = $(HOST_CXX) -o $@ $^
endif

CORE_OBJS := $(patsubst $(CORE)/%.cc,$(HOSTDIR)/core_%$(O),$(wildcard $(CORE)/*.cc))
CORE_DEPS := $(wildcard $(CORE)/*.h $(CORE)/cpu/*.inl $(CORE)/cpu/*/*.inl)

$(HOSTDIR)/core_%$(O): $(CORE)/%.cc $(CORE_DEPS) | $(HOSTDIR)
	$(compile_cxx)

$(HOSTDIR)/%$(O): %.cc $(CORE_DEPS) $(wildcard *.h) | $(HOSTDIR)
	$(compile_cxx)

ifneq (,$(PROGRAMS))
$(PROGRAMS:%=build/%$(EXE)): build/%$(EXE): $(HOSTDIR)/%$(O) $(CORE_OBJS)
	$(link)
endif

$(HOSTDIR):
	$(call makedir,$@)

clean:
	$(call rmtree,build)

.PHONY: all check clean
.SECONDARY:
