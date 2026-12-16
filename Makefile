# ==============================================================================
# Master Makefile - XiaoFang Secure Hacks
# ==============================================================================

TOOLCHAIN_PATH ?= $(HOME)/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin
CROSS_COMPILE  ?= arm-linux-

.PHONY: all src test hil_test release sdcard_image clean install_overlay

all: src

src:
	$(MAKE) -C src all TOOLCHAIN_PATH="$(TOOLCHAIN_PATH)" CROSS_COMPILE="$(CROSS_COMPILE)"

install_overlay:
	$(MAKE) -C src install TOOLCHAIN_PATH="$(TOOLCHAIN_PATH)" CROSS_COMPILE="$(CROSS_COMPILE)"

release:
	./scripts/build_release.sh

sdcard_image:
	./scripts/build_sdcard_image.sh

test:
	@echo ">>> Running host unit test suite..."
	$(MAKE) -C tests run

hil_test:
	@echo ">>> Running Hardware-in-the-Loop (HIL) Qualification Suite..."
	./tests/hil_test_suite.py

clean:
	$(MAKE) -C src clean
	$(MAKE) -C tests clean
