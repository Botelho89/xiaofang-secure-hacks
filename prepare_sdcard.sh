#!/bin/bash
# ==============================================================================
# XiaoFang SD Card Provisioning Tool
# Formats and prepares a microSD card for Xiaomi XiaoFang (Sonix SN98600 SoC)
# ==============================================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BOOT_SRC="$SCRIPT_DIR/custom_os/boot"
OVERLAY_SRC="$SCRIPT_DIR/custom_os/rootfs_overlay"

if [ "$(id -u)" -ne 0 ]; then
  echo "[-] This script must be executed as root (sudo)."
  echo "    Usage: sudo $0 /dev/sdX"
  exit 1
fi

TARGET_DEV="$1"

if [ -z "$TARGET_DEV" ]; then
  echo "=================================================================="
  echo "       XiaoFang SD Card Provisioner (Sonix SN98600)"
  echo "=================================================================="
  echo "Detected block devices on host:"
  lsblk -d -o NAME,SIZE,MODEL,TRAN,TYPE | grep -E "disk|NAME"
  echo "------------------------------------------------------------------"
  echo "Usage: sudo $0 <target_block_device>"
  echo "Example: sudo $0 /dev/sdb   (or /dev/mmcblk0)"
  exit 1
fi

if [ ! -b "$TARGET_DEV" ]; then
  echo "[-] Error: '$TARGET_DEV' is not a valid block device!"
  exit 1
fi

# Protection against accidental selection of root system device
ROOT_DEV="$(findmnt -n -o SOURCE / 2>/dev/null | sed 's/[0-9p].*//')"
if [ -n "$ROOT_DEV" ] && [[ "$TARGET_DEV" == *"$ROOT_DEV"* ]]; then
  echo "[-] CRITICAL: '$TARGET_DEV' matches your host root filesystem device!"
  echo "    Aborting immediately to prevent host data loss."
  exit 1
fi

echo "=================================================================="
echo "                   WARNING - DATA DESTRUCTION                     "
echo "=================================================================="
echo "Target device selected: $TARGET_DEV"
lsblk "$TARGET_DEV"
echo "------------------------------------------------------------------"
read -p "All data on $TARGET_DEV will be PERMANENTLY ERASED. Continue? (type 'yes'): " CONFIRM
if [ "$CONFIRM" != "yes" ]; then
  echo "[-] Operation cancelled by user."
  exit 0
fi

echo ""
echo "=================================================================="
echo "          WI-FI NETWORK CONFIGURATION (OPTIONAL)                  "
echo "=================================================================="
echo "If the camera was previously paired in the Mi Home mobile app,"
echo "it will automatically inherit Wi-Fi configuration from SPI NOR."
echo "Alternatively, provide SSID and password now to pre-configure"
echo "direct router connectivity onto the SD card."
echo "------------------------------------------------------------------"
read -p "Pre-configure Wi-Fi network now on the SD card? (y/N): " CFG_WIFI
CFG_WIFI="${CFG_WIFI:-N}"

WIFI_SSID=""
WIFI_PASS=""
if [ "$CFG_WIFI" = "y" ] || [ "$CFG_WIFI" = "Y" ] || [ "$CFG_WIFI" = "yes" ] || [ "$CFG_WIFI" = "YES" ]; then
  read -p "  -> Enter Wi-Fi network name (SSID): " WIFI_SSID
  read -s -p "  -> Enter Wi-Fi password (leave empty if open): " WIFI_PASS
  echo ""
  # Strip surrounding whitespace or accidental quotes
  WIFI_SSID="$(echo "$WIFI_SSID" | tr -d '"\r\n' | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"
  WIFI_PASS="$(echo "$WIFI_PASS" | tr -d '"\r\n')"
  if [ -n "$WIFI_SSID" ]; then
    echo "[+] Wi-Fi credentials registered: SSID '$WIFI_SSID'"
  fi
fi

echo "[+] Unmounting active partitions on $TARGET_DEV..."
for part in $(lsblk -ln -o PATH "$TARGET_DEV" | tail -n +2); do
  umount "$part" 2>/dev/null || true
done

echo "[+] Wiping existing partition tables..."
wipefs -a "$TARGET_DEV" 2>/dev/null || dd if=/dev/zero of="$TARGET_DEV" bs=1M count=10 status=none

echo "[+] Creating fresh MBR partition table..."
# Partition 1: 256MB FAT32 (Bootloader triggers / snx_autorun.sh / config)
# Partition 2: Remaining card space formatted as ext2 (Custom OS / RootFS Overlay)
parted -s "$TARGET_DEV" mklabel msdos
parted -s "$TARGET_DEV" mkpart primary fat32 1MiB 257MiB
parted -s "$TARGET_DEV" set 1 lba on
parted -s "$TARGET_DEV" mkpart primary ext2 257MiB 100%

sleep 2
partprobe "$TARGET_DEV" 2>/dev/null || true
sleep 1

# Detect partition naming scheme (/dev/sdb1 vs /dev/mmcblk0p1)
if [[ "$TARGET_DEV" =~ [0-9]$ ]]; then
  P1_DEV="${TARGET_DEV}p1"
  P2_DEV="${TARGET_DEV}p2"
else
  P1_DEV="${TARGET_DEV}1"
  P2_DEV="${TARGET_DEV}2"
fi

if [ ! -b "$P1_DEV" ] || [ ! -b "$P2_DEV" ]; then
  echo "[-] Error: Partitions $P1_DEV or $P2_DEV were not created properly."
  exit 1
fi

echo "[+] Formatting Partition 1 (FAT32) -> $P1_DEV..."
mkfs.vfat -F 32 -n "FANG_BOOT" "$P1_DEV"

echo "[+] Formatting Partition 2 (ext2) -> $P2_DEV..."
mkfs.ext2 -F -L "FANG_ROOTFS" -m 1 "$P2_DEV"

MNT_P1="$(mktemp -d /tmp/fang_p1.XXXXXX)"
MNT_P2="$(mktemp -d /tmp/fang_p2.XXXXXX)"

cleanup() {
  echo "[+] Unmounting temporary mount points..."
  sync
  umount "$MNT_P1" 2>/dev/null || true
  umount "$MNT_P2" 2>/dev/null || true
  rm -rf "$MNT_P1" "$MNT_P2"
}
trap cleanup EXIT

echo "[+] Mounting partitions temporarily..."
mount "$P1_DEV" "$MNT_P1"
mount "$P2_DEV" "$MNT_P2"

echo "[+] Deploying Partition 1 boot files (Stage 1 boot trigger)..."
if [ -d "$BOOT_SRC" ]; then
  # FAT32 does not support POSIX file ownership
  cp "$BOOT_SRC/snx_autorun.sh" "$MNT_P1"/
  [ -f "$BOOT_SRC/wifi.txt.example" ] && cp "$BOOT_SRC/wifi.txt.example" "$MNT_P1"/
fi
touch "$MNT_P1/ENABLE_CUSTOM_BOOT" "$MNT_P1/ENABLE_TEST_BOOT"

# If Wi-Fi credentials were provided interactively, write wifi.txt to FAT32
if [ -n "$WIFI_SSID" ]; then
  echo "[+] Storing supplied Wi-Fi credentials on FAT32 partition..."
  cat << EOF > "$MNT_P1/wifi.txt"
ssid=${WIFI_SSID}
password=${WIFI_PASS}
EOF
fi

echo "[+] Installing pivot execution script (pivot_boot.sh) on Partition 2..."
if [ -f "$BOOT_SRC/pivot_boot.sh" ]; then
  cp "$BOOT_SRC/pivot_boot.sh" "$MNT_P2/pivot_boot.sh"
  chmod 755 "$MNT_P2/pivot_boot.sh"
fi

echo "[+] Initializing system tree directories and linking transient paths to tmpfs RAM..."
mkdir -p "$MNT_P2"/proc "$MNT_P2"/sys "$MNT_P2"/dev "$MNT_P2"/tmp "$MNT_P2"/root "$MNT_P2"/mnt "$MNT_P2"/rom "$MNT_P2"/usr/sbin "$MNT_P2"/var "$MNT_P2"/var/lib
ln -sf /tmp/run "$MNT_P2"/var/run
ln -sf /tmp/log "$MNT_P2"/var/log
ln -sf /tmp/lock "$MNT_P2"/var/lock
ln -sf /tmp/misc "$MNT_P2"/var/lib/misc
chmod 1777 "$MNT_P2"/tmp

echo "[+] Synchronizing XiaoFang Secure OS rootfs overlay to Partition 2..."
if [ -d "$OVERLAY_SRC" ]; then
  cp -a "$OVERLAY_SRC"/. "$MNT_P2"/
fi

# Apply pre-configured Wi-Fi in wpa_supplicant.conf if supplied
if [ -n "$WIFI_SSID" ]; then
  if [ -n "$WIFI_PASS" ]; then
    cat << EOF > "$MNT_P2/etc/wpa_supplicant.conf"
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1

network={
	ssid="${WIFI_SSID}"
	key_mgmt=WPA-PSK
	pairwise=CCMP TKIP
	group=CCMP TKIP WEP104 WEP40
	psk="${WIFI_PASS}"
	scan_ssid=1
	priority=2
}
EOF
  else
    cat << EOF > "$MNT_P2/etc/wpa_supplicant.conf"
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1

network={
	ssid="${WIFI_SSID}"
	key_mgmt=NONE
}
EOF
  fi
fi

# Legacy path compatibility symlink (/media/mmcblk0p2/data/...)
mkdir -p "$MNT_P2/media/mmcblk0p2" 2>/dev/null || true
ln -sf / "$MNT_P2/media/mmcblk0p2/data" 2>/dev/null || true

echo "[+] Enforcing security permissions and execution bits..."
chmod 755 "$MNT_P1/snx_autorun.sh" 2>/dev/null || true
chown -R 0:0 "$MNT_P2" 2>/dev/null || true
chmod -R 755 "$MNT_P2"/bin "$MNT_P2"/sbin "$MNT_P2"/usr/bin "$MNT_P2"/usr/sbin "$MNT_P2"/lib "$MNT_P2"/usr/lib "$MNT_P2"/usr/share/udhcpc "$MNT_P2"/www "$MNT_P2"/etc/scripts 2>/dev/null || true
chmod 644 "$MNT_P2"/etc/scripts/10-telnetd "$MNT_P2"/etc/scripts/12-ftpd 2>/dev/null || true
chmod 755 "$MNT_P2"/etc/init.d/rcS "$MNT_P2"/pivot_boot.sh 2>/dev/null || true
chmod 600 "$MNT_P2"/etc/shadow "$MNT_P2"/etc/wpa_supplicant.conf "$MNT_P2"/etc/camera.conf "$MNT_P2"/etc/fang_web.conf "$MNT_P2"/etc/hostapd.conf 2>/dev/null || true

echo "[+] Flushing disk buffers to microSD card..."
sync

echo "=================================================================="
echo "          [SUCCESS] MicroSD card provisioned successfully!        "
echo "=================================================================="
echo "Booting Instructions:"
echo "1. Insert the microSD card into Xiaomi XiaoFang and power on (5V/1A)."
echo "2. Network Connectivity:"
if [ -n "$WIFI_SSID" ]; then
  echo "   -> Camera will automatically associate to '$WIFI_SSID' via DHCP."
else
  echo "   -> If previously paired: inherits Wi-Fi from internal SPI NOR."
  echo "   -> If unconfigured: launches 'XiaoFang-XXXX' AP at 192.168.4.1"
  echo "      for direct web browser onboarding."
  echo "   -> If router association is slow: retries DHCP persistently in background"
  echo "      (hold SETUP button for 3s to switch to AP mode on demand)."
  echo "   -> To configure offline on Windows/Mac: edit 'wifi.txt' on FAT32"
  echo "      with ssid=... and password=..."
fi
echo "3. Web management available at port 80; RTSP stream at port 554."
echo "=================================================================="
