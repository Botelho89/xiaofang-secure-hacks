# ==============================================================================
# Makefile for audio_diag (Low-level ALSA Mixer Diagnostic & Control Utility)
# ==============================================================================

TOOLCHAIN_PATH ?= /home/william/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin
CROSS_COMPILE  ?= arm-linux-

CXX   = $(TOOLCHAIN_PATH)/$(CROSS_COMPILE)g++
STRIP = $(TOOLCHAIN_PATH)/$(CROSS_COMPILE)strip

BUILD_DIR = build
TARGET    = $(BUILD_DIR)/audio_diag

INCLUDES  = -I../snx_rtsp_server/include
LIB_DIRS  = -L../../custom_os/rootfs_overlay/usr/lib
LIBS      = -lsnx_audio -lasound -lpthread

SRCS      = main.cpp ../snx_rtsp_server/compat.cpp
CXXFLAGS  = -O2 -Wall $(INCLUDES)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRCS) | $(BUILD_DIR)
	PATH="$(TOOLCHAIN_PATH):$$PATH" $(CXX) $(CXXFLAGS) $(SRCS) -o $(TARGET) $(LIB_DIRS) $(LIBS)
	$(STRIP) $(TARGET)
	@echo "[+] audio_diag built successfully in $(TARGET)"

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	@echo "[*] Cleaning audio_diag build artifacts..."
	rm -rf $(BUILD_DIR)

