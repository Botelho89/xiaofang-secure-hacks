#!/bin/sh
# ==============================================================================
# XiaoFang Bootloader Trigger (Sonix SN98600)
# Dispara o XiaoFang Secure OS via pivot/chroot para a Partição 2 do MicroSD
# ==============================================================================
[ -z "$MDEV" ] && MDEV="mmcblk0p1"

echo "$(date) - $0: Running (device: $MDEV)" >> /tmp/hacks.log 2>&1

# Monta partição ext2 do novo sistema operacional
mkdir -p /media/mmcblk0p2
mount -t ext2 /dev/mmcblk0p2 /media/mmcblk0p2 2>/dev/null || true

# Se a chave de ativação estiver presente, transfere o controle para o novo SO
if [ -f "/media/$MDEV/ENABLE_CUSTOM_BOOT" ] || [ -f "/media/$MDEV/ENABLE_TEST_BOOT" ]; then
  if [ -x "/media/mmcblk0p2/pivot_boot.sh" ]; then
    echo "Starting XiaoFang Secure OS via pivot_boot..." >> /tmp/hacks.log 2>&1
    /media/mmcblk0p2/pivot_boot.sh
    exit 0
  fi
fi
