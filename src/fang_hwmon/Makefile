TOOLCHAIN_PATH ?= $(HOME)/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin
CROSS_COMPILE ?= arm-linux-
CC = $(TOOLCHAIN_PATH)/$(CROSS_COMPILE)gcc
STRIP = $(TOOLCHAIN_PATH)/$(CROSS_COMPILE)strip
READELF = $(TOOLCHAIN_PATH)/$(CROSS_COMPILE)readelf
PATCHELF ?= $(shell command -v patchelf 2>/dev/null || echo ../snx_rtsp_server/tools/patchelf)

BUILD_DIR ?= build
COMPAT_INC = $(BUILD_DIR)/compat_inc
SYSROOT_TYPESIZES = $(TOOLCHAIN_PATH)/../arm-buildroot-linux-uclibcgnueabi/sysroot/usr/include/bits/typesizes.h
TARGET = $(BUILD_DIR)/fang-hwmon

CFLAGS ?= -O2 -Wall -Wextra -std=gnu99

.PHONY: all clean

all: $(TARGET)

$(TARGET): main.c osd_font.h motion_math.h | $(BUILD_DIR)
	@INC_FLAG=""; \
	if [ -f "$(SYSROOT_TYPESIZES)" ]; then \
		mkdir -p "$(COMPAT_INC)/bits"; \
		sed -e 's/#define __TIME_T_TYPE[[:space:]]\+__S64_TYPE/#define __TIME_T_TYPE\t\t__SLONGWORD_TYPE/' \
		    -e 's/#define __SUSECONDS_T_TYPE[[:space:]]\+__S64_TYPE/#define __SUSECONDS_T_TYPE\t__SLONGWORD_TYPE/' \
		    "$(SYSROOT_TYPESIZES)" > "$(COMPAT_INC)/bits/typesizes.h"; \
		INC_FLAG="-I$(COMPAT_INC)"; \
	fi; \
	$(CC) $(CFLAGS) $$INC_FLAG $< -o $@
	@if $(READELF) -d $@ | grep -q "ld-uClibc.so.1"; then \
		$(PATCHELF) --remove-needed ld-uClibc.so.1 $@ || { \
			TMP=$$(mktemp -d); cp "$(PATCHELF)" "$$TMP/patchelf" && chmod 755 "$$TMP/patchelf" && \
			"$$TMP/patchelf" --remove-needed ld-uClibc.so.1 $@ && rm -rf "$$TMP"; \
		}; \
	fi
	$(STRIP) $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)
