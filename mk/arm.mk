# The Arm toolchain: ARM_CC and ARM_OBJCOPY, from PREFIX.
include $(dir $(lastword $(MAKEFILE_LIST)))platform.mk

PREFIX ?= arm-none-eabi
arm_tool = $(PREFIX)-$(1)

define NO_ARM_GCC
$(PREFIX)-gcc was not found, on PATH or where Arm's installers put it.
Install it from an administrator prompt:
    winget install Arm.GnuArmEmbeddedToolchain
or, if it is installed elsewhere, add its bin folder to PATH and open a new prompt
endef

# Arm's current Windows installer does not touch PATH, so look where it installs as well.
ifdef WINDOWS
ifneq (,$(BUILDING))
ifeq (,$(findstring /,$(PREFIX))$(findstring \,$(PREFIX)))
ARM_FOUND := $(call tools,arm $(PREFIX))
ifeq (,$(ARM_FOUND))
$(error $(NO_ARM_GCC))
endif
ARM_BIN := $(call answer,bin,$(ARM_FOUND))
ifneq (,$(ARM_BIN))
arm_tool = "$(ARM_BIN)/$(PREFIX)-$(1)"
endif
endif
endif
endif

ARM_CC      = $(call arm_tool,gcc)
ARM_OBJCOPY = $(call arm_tool,objcopy)
