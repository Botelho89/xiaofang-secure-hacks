#!/bin/sh
# ==============================================================================
# XiaoFang Bootloader Trigger (Sonix SN98600)
# Hands off execution to XiaoFang Secure OS via pivot/chroot on MicroSD Partition 2
# ==============================================================================
[ -z "$MDEV" ] && MDEV="mmcblk0p1"

echo "$(date) - $0: Running (device: $MDEV)" >> /tmp/hacks.log 2>&1

# Mount ext2 partition hosting custom rootfs
mkdir -p /media/mmcblk0p2
mount -t ext2 /dev/mmcblk0p2 /media/mmcblk0p2 2>/dev/null || true

# If boot flag file exists, hand over control to custom OS
if [ -f "/media/$MDEV/ENABLE_CUSTOM_BOOT" ] || [ -f "/media/$MDEV/ENABLE_TEST_BOOT" ]; then
  if [ -x "/media/mmcblk0p2/pivot_boot.sh" ]; then
    echo "Starting XiaoFang Secure OS via pivot_boot..." >> /tmp/hacks.log 2>&1
    /media/mmcblk0p2/pivot_boot.sh
    exit 0
  fi
fi
