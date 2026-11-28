#!/bin/bash
# ==============================================================================
# XiaoFang SPI NOR Flash Backup Tool (READ-ONLY)
#
# Copies every MTD partition of a camera running XiaoFang Secure OS to this
# computer over SSH and verifies each copy against an MD5 computed on the
# camera itself. Nothing is ever written to the camera's flash.
#
# Usage: ./backup_flash.sh <CAMERA_IP> [output_dir]
#   output_dir defaults to stock_firmware/backup_flash_mtd/<MAC>/
#   SSH password defaults to the factory "ismart12"; set SSHPASS=... to use
#   another one non-interactively (requires sshpass), otherwise ssh prompts.
# ==============================================================================

set -euo pipefail

CAM_IP="${1:-}"
if [ -z "$CAM_IP" ]; then
  echo "Usage: $0 <CAMERA_IP> [output_dir]"
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CTL_DIR="$(mktemp -d)"
trap 'ssh -o ControlPath="$CTL_DIR/ctl" -O exit "root@$CAM_IP" 2>/dev/null || true; rm -rf "$CTL_DIR"' EXIT

SSH_OPTS=(-o ControlMaster=auto -o ControlPath="$CTL_DIR/ctl" -o ControlPersist=120
          -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10)

# Use sshpass when available so the user is not prompted once per partition.
if command -v sshpass >/dev/null 2>&1; then
  export SSHPASS="${SSHPASS:-ismart12}"
  SSH=(sshpass -e ssh "${SSH_OPTS[@]}")
else
  echo "[i] sshpass not found: ssh will ask for the camera password once."
  SSH=(ssh "${SSH_OPTS[@]}")
fi

# stdin is detached so ssh never swallows the partition list read by the loop.
cam() { "${SSH[@]}" "root@$CAM_IP" "$@" < /dev/null; }

echo "[+] Connecting to root@$CAM_IP..."
PROC_MTD="$(cam 'cat /proc/mtd')"
MAC="$(cam 'cat /sys/class/net/wlan0/address 2>/dev/null' | tr -d ':\r\n' | tr 'a-f' 'A-F')"
[ -z "$MAC" ] && MAC="unknown_mac"

OUT_DIR="${2:-$SCRIPT_DIR/stock_firmware/backup_flash_mtd/$MAC}"
mkdir -p "$OUT_DIR"
echo "[+] Saving backup of camera $MAC into: $OUT_DIR"
echo "$PROC_MTD" > "$OUT_DIR/proc_mtd.txt"

: > "$OUT_DIR/MD5SUMS"
FAIL=0
# /proc/mtd lines look like: mtd0: 000c0000 00010000 "uboot"
while read -r dev size _erase name; do
  dev="${dev%:}"
  case "$dev" in mtd[0-9]*) ;; *) continue ;; esac
  name="${name//\"/}"
  expected=$((16#$size))
  out="$OUT_DIR/$dev.bin"

  printf '    %-5s %-10s %8d KB ... ' "$dev" "$name" $((expected / 1024))
  cam "cat /dev/$dev" > "$out"
  actual=$(stat -c %s "$out")
  local_md5=$(md5sum "$out" | awk '{print $1}')
  remote_md5=$(cam "md5sum /dev/$dev" | awk '{print $1}')

  if [ "$actual" -eq "$expected" ] && [ "$local_md5" = "$remote_md5" ]; then
    echo "OK ($local_md5)"
    echo "$local_md5  $dev.bin" >> "$OUT_DIR/MD5SUMS"
  else
    echo "MISMATCH (size $actual/$expected, md5 $local_md5 vs $remote_md5)"
    FAIL=1
  fi
done <<< "$PROC_MTD"

if [ "$FAIL" -ne 0 ]; then
  echo "[-] At least one partition did not verify. Run the script again."
  exit 1
fi

# Rebuild a full image from the partitions in flash order.
cat $(awk '/^mtd[0-9]+:/ {sub(":","",$1); print $1}' "$OUT_DIR/proc_mtd.txt" | sed "s|^|$OUT_DIR/|; s|$|.bin|") \
  > "$OUT_DIR/full_flash.bin"
(cd "$OUT_DIR" && md5sum full_flash.bin >> MD5SUMS)

echo "[+] Backup complete and verified. Keep this folder somewhere safe:"
echo "    $OUT_DIR"
echo "    (Verify later with: cd \"$OUT_DIR\" && md5sum -c MD5SUMS)"
