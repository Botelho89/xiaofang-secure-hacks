CC ?= arm-linux-gcc
STRIP ?= arm-linux-strip
CFLAGS ?= -O2 -Wall -I../snx_rtsp_server/include
LDFLAGS ?= -L../../custom_os/rootfs_overlay/usr/lib -lsnx_vc -lsnx_isp -lsnx_rc -lpthread

TARGET = snx_snapshot

all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)
	$(STRIP) $@

clean:
	rm -f $(TARGET)
