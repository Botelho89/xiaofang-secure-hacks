CROSS_COMPILE ?= arm-linux-
CC = $(CROSS_COMPILE)gcc
STRIP = $(CROSS_COMPILE)strip

BUILD_DIR ?= build
TARGET = $(BUILD_DIR)/snx_snapshot

CFLAGS ?= -O2 -Wall -I../snx_rtsp_server/include
LDFLAGS ?= -L../../custom_os/rootfs_overlay/usr/lib -lsnx_vc -lsnx_isp -lsnx_rc -lpthread

.PHONY: all clean

all: $(TARGET)

$(TARGET): main.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)
	$(STRIP) $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)
