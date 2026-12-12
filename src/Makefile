# ==============================================================================
# Source Subsystem Makefile - XiaoFang Secure Hacks (src/)
# ==============================================================================

TOOLCHAIN_PATH ?= $(HOME)/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin
CROSS_COMPILE  ?= arm-linux-

OVERLAY_BIN_DIR = ../custom_os/rootfs_overlay/usr/bin

.PHONY: all rtsp snapshot audio_diag hwmon install clean

all: rtsp snapshot audio_diag hwmon

rtsp:
	@echo ">>> [1/4] Building snx_rtsp_server in src/snx_rtsp_server/build/..."
	PATH="$(TOOLCHAIN_PATH):$$PATH" TOOLCHAIN_PATH="$(TOOLCHAIN_PATH)" CROSS_COMPILE="$(CROSS_COMPILE)" $(MAKE) -C snx_rtsp_server

snapshot:
	@echo ">>> [2/4] Building snx_snapshot in src/snx_snapshot/build/..."
	PATH="$(TOOLCHAIN_PATH):$$PATH" $(MAKE) -C snx_snapshot CROSS_COMPILE="$(TOOLCHAIN_PATH)/$(CROSS_COMPILE)"

audio_diag:
	@echo ">>> [3/4] Building audio_diag in src/audio_diag/build/..."
	PATH="$(TOOLCHAIN_PATH):$$PATH" $(MAKE) -C audio_diag TOOLCHAIN_PATH="$(TOOLCHAIN_PATH)" CROSS_COMPILE="$(CROSS_COMPILE)"

hwmon:
	@echo ">>> [4/4] Building fang-hwmon in src/fang_hwmon/build/..."
	PATH="$(TOOLCHAIN_PATH):$$PATH" $(MAKE) -C fang_hwmon TOOLCHAIN_PATH="$(TOOLCHAIN_PATH)" CROSS_COMPILE="$(CROSS_COMPILE)"

install: all
	@echo ">>> Installing compiled binaries to $(OVERLAY_BIN_DIR)..."
	mkdir -p $(OVERLAY_BIN_DIR)
	cp -f snx_rtsp_server/build/snx_rtsp_server $(OVERLAY_BIN_DIR)/snx_rtsp_server_auth
	ln -sf snx_rtsp_server_auth $(OVERLAY_BIN_DIR)/snx_rtsp_server
	cp -f snx_snapshot/build/snx_snapshot $(OVERLAY_BIN_DIR)/snx_snapshot
	cp -f audio_diag/build/audio_diag $(OVERLAY_BIN_DIR)/audio_diag
	cp -f fang_hwmon/build/fang-hwmon $(OVERLAY_BIN_DIR)/fang-hwmon
	@echo "[+] RootFS overlay updated successfully!"

clean:
	@echo ">>> Cleaning all source component builds..."
	$(MAKE) -C snx_rtsp_server clean
	$(MAKE) -C snx_snapshot clean
	$(MAKE) -C audio_diag clean
	$(MAKE) -C fang_hwmon clean

