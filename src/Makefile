# ==============================================================================
# Source Subsystem Makefile - XiaoFang Secure Hacks (src/)
# ==============================================================================

TOOLCHAIN_PATH ?= /home/william/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin
CROSS_COMPILE  ?= arm-linux-

OVERLAY_BIN_DIR = ../custom_os/rootfs_overlay/usr/bin

.PHONY: all rtsp snapshot audio_diag install clean

all: rtsp snapshot audio_diag

rtsp:
	@echo ">>> [1/3] Building snx_rtsp_server in src/snx_rtsp_server/build/..."
	PATH="$(TOOLCHAIN_PATH):$$PATH" TOOLCHAIN_PATH="$(TOOLCHAIN_PATH)" CROSS_COMPILE="$(CROSS_COMPILE)" $(MAKE) -C snx_rtsp_server

snapshot:
	@echo ">>> [2/3] Building snx_snapshot in src/snx_snapshot/build/..."
	PATH="$(TOOLCHAIN_PATH):$$PATH" $(MAKE) -C snx_snapshot CROSS_COMPILE="$(TOOLCHAIN_PATH)/$(CROSS_COMPILE)"

audio_diag:
	@echo ">>> [3/3] Building audio_diag in src/audio_diag/build/..."
	PATH="$(TOOLCHAIN_PATH):$$PATH" $(MAKE) -C audio_diag TOOLCHAIN_PATH="$(TOOLCHAIN_PATH)" CROSS_COMPILE="$(CROSS_COMPILE)"

install: all
	@echo ">>> Installing compiled binaries to $(OVERLAY_BIN_DIR)..."
	mkdir -p $(OVERLAY_BIN_DIR)
	cp -f snx_rtsp_server/build/snx_rtsp_server $(OVERLAY_BIN_DIR)/snx_rtsp_server_auth
	ln -sf snx_rtsp_server_auth $(OVERLAY_BIN_DIR)/snx_rtsp_server
	cp -f snx_snapshot/build/snx_snapshot $(OVERLAY_BIN_DIR)/snx_snapshot
	cp -f audio_diag/build/audio_diag $(OVERLAY_BIN_DIR)/audio_diag
	@echo "[+] RootFS overlay updated successfully!"

clean:
	@echo ">>> Cleaning all source component builds..."
	$(MAKE) -C snx_rtsp_server clean
	$(MAKE) -C snx_snapshot clean
	$(MAKE) -C audio_diag clean

