#!/bin/sh
# ==============================================================================
# XiaoFang Secure OS - Root Transition Script (pivot / chroot)
# ==============================================================================

NEW_ROOT="/media/mmcblk0p2"
LOG_FILE="/media/mmcblk0p1/custom_boot.log"

# Rotate previous boot log (keep 1 backup on FAT32)
if [ -s "$LOG_FILE" ]; then
    cp -f "$LOG_FILE" "${LOG_FILE}.1" 2>/dev/null || true
fi

echo "==========================================================" > "$LOG_FILE"
echo " [XiaoFang Secure OS] Starting transition to Custom OS..." >> "$LOG_FILE"
echo " Date: $(date)" >> "$LOG_FILE"
echo "==========================================================" >> "$LOG_FILE"

# 1. Verify custom rootfs exists on SD card
if [ ! -d "$NEW_ROOT/bin" ] || [ ! -f "$NEW_ROOT/etc/init.d/rcS" ]; then
    echo "[-] ERROR: Custom rootfs not found at $NEW_ROOT!" >> "$LOG_FILE"
    echo "    Aborting custom boot and falling back to stock system." >> "$LOG_FILE"
    exit 1
fi

# NOTE: never bind-mount over stock applets such as /sbin/syslogd. On the
# stock rootfs they are symlinks to /bin/busybox, and mount follows symlinks,
# so the bind would replace busybox itself and break every later command
# (including chroot). Duplicate stock loggers are handled inside rcS (1.2).

# 2. Bind mount essential pseudo-filesystems
echo "[+] Binding /proc, /sys, /dev, and /dev/pts into target rootfs..." >> "$LOG_FILE"
mkdir -p "$NEW_ROOT/proc" "$NEW_ROOT/sys" "$NEW_ROOT/dev" "$NEW_ROOT/tmp" "$NEW_ROOT/rom" "$NEW_ROOT/usr/share/udhcpc"

mount -t proc none "$NEW_ROOT/proc" 2>/dev/null
mount -t sysfs none "$NEW_ROOT/sys" 2>/dev/null
mount --bind /dev "$NEW_ROOT/dev" 2>/dev/null
mount -t devpts devpts "$NEW_ROOT/dev/pts" 2>/dev/null

# 2.1 Smart Wi-Fi Provisioning (FAT32 wifi.txt -> Stock Flash Inheritance -> Auto AP)
if [ -f "/media/mmcblk0p1/wifi.txt" ]; then
    w_ssid="$(grep -i '^ssid=' /media/mmcblk0p1/wifi.txt 2>/dev/null | head -n 1 | cut -d= -f2- | tr -d '\r\n"')"
    w_pass="$(grep -iE '^(psk|password|pass)=' /media/mmcblk0p1/wifi.txt 2>/dev/null | head -n 1 | cut -d= -f2- | tr -d '\r\n"')"
    if [ -n "$w_ssid" ]; then
        echo "[+] Configuring Wi-Fi from /media/mmcblk0p1/wifi.txt (SSID: $w_ssid)..." >> "$LOG_FILE"
        if [ -n "$w_pass" ]; then
            cat << EOF > "$NEW_ROOT/etc/wpa_supplicant.conf"
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1

network={
	ssid="${w_ssid}"
	key_mgmt=WPA-PSK
	pairwise=CCMP TKIP
	group=CCMP TKIP WEP104 WEP40
	psk="${w_pass}"
	scan_ssid=1
	priority=2
}
EOF
        else
            cat << EOF > "$NEW_ROOT/etc/wpa_supplicant.conf"
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1

network={
	ssid="${w_ssid}"
	key_mgmt=NONE
}
EOF
        fi
        chmod 600 "$NEW_ROOT/etc/wpa_supplicant.conf"
        # wifi.txt is a one-shot provisioning file: remove it once applied so
        # the plaintext password does not linger on FAT32 and later changes
        # made in the web console are not overwritten on the next boot.
        rm -f /media/mmcblk0p1/wifi.txt
        echo "[+] wifi.txt applied and removed from the FAT32 partition." >> "$LOG_FILE"
    fi
elif [ -f "/media/mmcblk0p1/wpa_supplicant.conf" ] && ! grep -qE "YOUR_WIFI_SSID|SUA_REDE_WIFI" "/media/mmcblk0p1/wpa_supplicant.conf" 2>/dev/null; then
    echo "[+] Applying FAT32 Wi-Fi configuration (wpa_supplicant.conf)..." >> "$LOG_FILE"
    cp -a /media/mmcblk0p1/wpa_supplicant.conf "$NEW_ROOT/etc/wpa_supplicant.conf"
    chmod 600 "$NEW_ROOT/etc/wpa_supplicant.conf"
elif [ -f "/etc/wpa_supplicant.conf" ]; then
    if [ ! -f "$NEW_ROOT/etc/wpa_supplicant.conf" ] || grep -qE "YOUR_WIFI_SSID|SUA_REDE_WIFI" "$NEW_ROOT/etc/wpa_supplicant.conf" 2>/dev/null; then
        echo "[+] Inheriting stock camera Wi-Fi configuration from SPI flash..." >> "$LOG_FILE"
        cp -a /etc/wpa_supplicant.conf "$NEW_ROOT/etc/wpa_supplicant.conf"
        chmod 600 "$NEW_ROOT/etc/wpa_supplicant.conf"
    fi
fi

# 3. Transfer execution to custom OS init within chroot
echo "[+] Launching /etc/init.d/rcS inside chroot environment..." >> "$LOG_FILE"
echo "==========================================================" >> "$LOG_FILE"

# Spawn custom init, redirecting boot telemetry to FAT32 log
chroot "$NEW_ROOT" /bin/sh /etc/init.d/rcS >> "$LOG_FILE" 2>&1 &

echo "[+] XiaoFang Secure OS successfully launched in background!" >> "$LOG_FILE"
