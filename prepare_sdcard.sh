#!/bin/bash
# ==============================================================================
# XiaoFang SD Card Provisioning Tool
# Formats and prepares a microSD card for Xiaomi XiaoFang (Sonix SN98600 SoC)
# ==============================================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BOOT_SRC="$SCRIPT_DIR/custom_os/boot"
OVERLAY_SRC="$SCRIPT_DIR/custom_os/rootfs_overlay"

RECOVERY_IMG="$SCRIPT_DIR/stock_firmware/downgrade_recovery/FIRMWARE_660R.bin"

usage() {
  cat << EOF
XiaoFang Secure OS - MicroSD Card Provisioning Tool (Sonix SN98600)

Usage:
  sudo $0 <DEVICE>              Install XiaoFang Secure OS (normal mode)
  sudo $0 --recovery <DEVICE>   Create stock 3.0.3.56 downgrade/recovery card
  $0 -h | --help                Show this help message

Modes:
  (default)   Normal installation — formats the card with two partitions:
                p1 (256 MiB FAT32, FANG_BOOT):   boot trigger (snx_autorun.sh),
                                                 flags, wifi.txt.example, logs.
                p2 (rest of card, ext2, FANG_ROOTFS): full XiaoFang Secure OS.
              Optionally prompts for your 2.4 GHz Wi-Fi credentials.

  --recovery  Stock firmware downgrade (version 3.0.3.56) — formats the card
              with a single FAT32 partition (FANG_RECOV) containing only
              FIRMWARE_660R.bin. Use this ONLY if your camera runs a newer
              stock firmware (> 3.0.3.56) that ignores the Secure OS card:
                1. Flash --recovery, insert card, hold SETUP (~15s) while
                   plugging in power to restore stock 3.0.3.56.
                2. Re-run this script WITHOUT --recovery to install the OS.

Examples:
  sudo $0 /dev/sdb                  # Install XiaoFang Secure OS
  sudo $0 /dev/mmcblk0              # Built-in SD card reader
  sudo $0 --recovery /dev/sdb       # Create 3.0.3.56 downgrade card

Notes:
  - Always pass the whole disk (/dev/sdb, /dev/mmcblk0), NOT a partition.
  - The script refuses to touch the disk hosting your computer's OS.
  - Full step-by-step guide: docs/user/INSTALL.md
EOF
}

MODE="install"
if [ "${1:-}" = "--recovery" ]; then
  MODE="recovery"
  shift
elif [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
  usage
  exit 0
fi

if [ "$(id -u)" -ne 0 ]; then
  echo "[-] This script must be executed as root (sudo)."
  usage
  exit 1
fi

# Host tools required to partition and format the card
MISSING=""
for tool in lsblk findmnt wipefs parted partprobe mkfs.vfat mkfs.ext2; do
  command -v "$tool" >/dev/null 2>&1 || MISSING="$MISSING $tool"
done
if [ -n "$MISSING" ]; then
  echo "[-] Missing host tools:$MISSING"
  echo "    Debian/Ubuntu: sudo apt install parted dosfstools e2fsprogs util-linux"
  echo "    Fedora:        sudo dnf install parted dosfstools e2fsprogs util-linux"
  echo "    Arch:          sudo pacman -S parted dosfstools e2fsprogs util-linux"
  exit 1
fi

TARGET_DEV="${1:-}"

if [ -z "$TARGET_DEV" ]; then
  echo "=================================================================="
  echo "       XiaoFang SD Card Provisioner (Sonix SN98600)"
  echo "=================================================================="
  echo "Disks on this computer (insert the card and look for it; RM=1 means removable):"
  lsblk -d -o NAME,SIZE,MODEL,TRAN,RM,TYPE | grep -E "disk|NAME"
  echo "------------------------------------------------------------------"
  usage
  exit 1
fi

if [ ! -b "$TARGET_DEV" ]; then
  echo "[-] Error: '$TARGET_DEV' is not a valid block device!"
  exit 1
fi

# Must be a whole disk (/dev/sdb), not a partition (/dev/sdb1)
if [ "$(lsblk -dno TYPE "$TARGET_DEV" 2>/dev/null)" != "disk" ]; then
  echo "[-] Error: '$TARGET_DEV' is not a whole disk."
  echo "    Pass the disk itself (e.g. /dev/sdb or /dev/mmcblk0), not a partition."
  exit 1
fi

# Protection against wiping a disk this computer is running from
TARGET_NAME="$(basename "$(readlink -f "$TARGET_DEV")")"
for mp in / /boot /boot/efi /home /usr /var; do
  # btrfs reports "/dev/sda2[/@]": strip the subvolume suffix
  src="$(findmnt -n -o SOURCE "$mp" 2>/dev/null | sed 's/\[.*\]$//')"
  [ -b "$src" ] || continue
  for disk in $(lsblk -nrso NAME,TYPE "$src" 2>/dev/null | awk '$2 == "disk" {print $1}'); do
    if [ "$disk" = "$TARGET_NAME" ]; then
      echo "[-] CRITICAL: '$TARGET_DEV' holds this computer's '$mp' filesystem!"
      echo "    Aborting immediately to prevent host data loss."
      exit 1
    fi
  done
done

if [ "$MODE" = "recovery" ] && [ ! -f "$RECOVERY_IMG" ]; then
  echo "[-] Error: recovery image not found at $RECOVERY_IMG"
  exit 1
fi

echo "=================================================================="
echo "                   WARNING - DATA DESTRUCTION                     "
echo "=================================================================="
echo "Target device selected: $TARGET_DEV"
lsblk -o NAME,SIZE,MODEL,FSTYPE,LABEL,MOUNTPOINT "$TARGET_DEV"
echo "------------------------------------------------------------------"
read -p "All data on $TARGET_DEV will be PERMANENTLY ERASED. Continue? (type 'yes'): " CONFIRM
if [ "$CONFIRM" != "yes" ]; then
  echo "[-] Operation cancelled by user."
  exit 0
fi

unmount_target() {
  echo "[+] Unmounting active partitions on $TARGET_DEV..."
  for part in $(lsblk -ln -o PATH "$TARGET_DEV" | tail -n +2); do
    umount "$part" 2>/dev/null || true
  done
}

# Partition naming scheme (/dev/sdb1 vs /dev/mmcblk0p1)
part_name() {
  if [[ "$TARGET_DEV" =~ [0-9]$ ]]; then
    echo "${TARGET_DEV}p$1"
  else
    echo "${TARGET_DEV}$1"
  fi
}

# ------------------------------------------------------------------------------
# Recovery mode: one FAT32 partition holding the stock 3.0.3.56 image
# ------------------------------------------------------------------------------
if [ "$MODE" = "recovery" ]; then
  unmount_target
  echo "[+] Creating a single FAT32 partition..."
  wipefs -a "$TARGET_DEV" >/dev/null 2>&1 || dd if=/dev/zero of="$TARGET_DEV" bs=1M count=10 status=none
  parted -s "$TARGET_DEV" mklabel msdos
  parted -s "$TARGET_DEV" mkpart primary fat32 1MiB 100%
  parted -s "$TARGET_DEV" set 1 lba on
  sleep 2
  partprobe "$TARGET_DEV" 2>/dev/null || true
  udevadm settle 2>/dev/null || true
  sleep 1
  unmount_target
  R_DEV="$(part_name 1)"
  if [ ! -b "$R_DEV" ]; then
    echo "[-] Error: partition $R_DEV was not created properly."
    exit 1
  fi
  mkfs.vfat -F 32 -n "FANG_RECOV" "$R_DEV" >/dev/null
  MNT_R="$(mktemp -d /tmp/fang_recovery.XXXXXX)"
  mount "$R_DEV" "$MNT_R"
  echo "[+] Copying FIRMWARE_660R.bin to the card..."
  cp "$RECOVERY_IMG" "$MNT_R/FIRMWARE_660R.bin"
  sync
  if ! cmp -s "$RECOVERY_IMG" "$MNT_R/FIRMWARE_660R.bin"; then
    umount "$MNT_R"; rmdir "$MNT_R"
    echo "[-] Error: the copy on the card does not match the original. Try another card."
    exit 1
  fi
  umount "$MNT_R"
  rmdir "$MNT_R"
  echo "=================================================================="
  echo "     [SUCCESS] Downgrade card ready (stock firmware 3.0.3.56)     "
  echo "=================================================================="
  echo "1. Unplug the camera and insert this card."
  echo "2. Hold the SETUP button (paperclip) and plug the power back in."
  echo "3. Keep holding ~15 s until the LED is solid yellow/orange, then release."
  echo "4. Wait 2-3 minutes. Do NOT unplug the camera while it flashes."
  echo "5. When it has rebooted, unplug it and run this script again WITHOUT"
  echo "   --recovery to install XiaoFang Secure OS on the same card:"
  echo "       sudo $0 $TARGET_DEV"
  echo "=================================================================="
  exit 0
fi

echo ""
echo "=================================================================="
echo "          WI-FI NETWORK CONFIGURATION (OPTIONAL)                  "
echo "=================================================================="
echo "Enter your Wi-Fi now so the camera joins your network on first boot."
echo "The camera only supports 2.4 GHz networks with WPA/WPA2-PSK (no 5 GHz,"
echo "no WPA3-only). If you skip this, the camera reuses the Wi-Fi saved by"
echo "the Mi Home app, or opens its own 'XiaoFang-XXXX' setup hotspot."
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

unmount_target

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
udevadm settle 2>/dev/null || true
sleep 1
unmount_target

P1_DEV="$(part_name 1)"
P2_DEV="$(part_name 2)"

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
echo "Next steps:"
echo "1. Insert the card into the camera (stock firmware <= 3.0.3.56) and"
echo "   power it on with a good 5V/1A supply. Boot takes about 1 minute."
echo "2. Status LED: blinking orange = joining Wi-Fi, solid orange = online,"
echo "   solid blue = setup hotspot 'XiaoFang-XXXX' (open http://192.168.4.1/)."
if [ -n "$WIFI_SSID" ]; then
  echo "   The camera will join '$WIFI_SSID' and get its IP from your router (DHCP)."
else
  echo "   No Wi-Fi given: the camera reuses the Mi Home Wi-Fi if it has one,"
  echo "   otherwise it opens the setup hotspot. You can also create wifi.txt"
  echo "   on the FANG_BOOT partition (see wifi.txt.example) from any computer."
fi
echo "   Holding SETUP for 3 s toggles between your Wi-Fi and the hotspot."
echo "3. Find the camera's IP in your router's client list, then open"
echo "   http://<CAMERA_IP>/  (user: admin, password: ismart12)"
echo "   and CHANGE THE PASSWORD on the Security page right away."
echo "4. Stream: rtsp://admin:ismart12@<CAMERA_IP>:554/unicast"
echo "   (change the RTSP password on the Camera page)."
echo ""
echo "Nothing happening? Read custom_boot.log on the FANG_BOOT partition."
echo "Full guide: docs/user/INSTALL.md"
echo "=================================================================="
