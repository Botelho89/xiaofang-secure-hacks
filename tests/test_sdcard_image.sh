#!/usr/bin/env bash
# ==============================================================================
# test_sdcard_image.sh - Host validation for scripts/build_sdcard_image.sh
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
IMG_GZ="$PROJECT_ROOT/build/images/xiaofang-os-9.9.9-test-sdcard.img.gz"

WORK="$(mktemp -d "${TMPDIR:-/tmp}/fang-img-test.XXXXXX")"
cleanup() {
    rm -rf "$WORK" "$IMG_GZ" "${IMG_GZ}.sha256"
}
trap cleanup EXIT

echo "[TEST] Running prebuilt MicroSD image builder validation..."

"$PROJECT_ROOT/scripts/build_sdcard_image.sh" "9.9.9-test" >/dev/null
[ -f "$IMG_GZ" ] && [ -f "${IMG_GZ}.sha256" ]
(cd "$(dirname "$IMG_GZ")" && sha256sum -c "$(basename "${IMG_GZ}.sha256")" >/dev/null)
echo "  [PASS] Built and SHA256-verified $(basename "$IMG_GZ")"

RAW_IMG="$WORK/sdcard.img"
gzip -dc "$IMG_GZ" > "$RAW_IMG"

# 1. Verify MBR partition table
MBR_DUMP="$(sfdisk -d "$RAW_IMG")"
echo "$MBR_DUMP" | grep -qE "start=\s*2048,\s*size=\s*131072,\s*type=c"
echo "$MBR_DUMP" | grep -qE "start=\s*133120,\s*size=\s*131072,\s*type=83"
echo "  [PASS] MBR layout verified (p1: FAT32 LBA 64 MiB, p2: ext2 64 MiB)"

# 2. Extract and check Partition 1 (FAT32)
P1="$WORK/p1.vfat"
dd if="$RAW_IMG" of="$P1" bs=512 skip=2048 count=131072 status=none
fsck.vfat -n "$P1" >/dev/null

# Verify LFN filenames and exact byte-for-byte content of snx_autorun.sh in FAT32
python3 - "$P1" "$PROJECT_ROOT/custom_os/boot/snx_autorun.sh" << 'PYEOF'
import struct, sys

fat_path, expected_autorun = sys.argv[1], sys.argv[2]
with open(fat_path, "rb") as f:
    bpb = f.read(512)
    bps = struct.unpack_from("<H", bpb, 11)[0]
    spc = bpb[13]
    rsvd = struct.unpack_from("<H", bpb, 14)[0]
    nfats = bpb[16]
    spf = struct.unpack_from("<I", bpb, 36)[0]
    root_clus = struct.unpack_from("<I", bpb, 44)[0]
    cbytes = bps * spc
    fat_off = rsvd * bps
    data_off = (rsvd + nfats * spf) * bps
    f.seek(fat_off)
    fat = f.read(spf * bps)

    def next_clus(c):
        return struct.unpack_from("<I", fat, c * 4)[0] & 0x0FFFFFFF

    def read_chain(c, size):
        if c == 0 or size == 0:
            return b""
        out = bytearray()
        while 2 <= c < 0x0FFFFFF8 and len(out) < size:
            f.seek(data_off + (c - 2) * cbytes)
            out.extend(f.read(cbytes))
            c = next_clus(c)
        return bytes(out[:size])

    f.seek(data_off + (root_clus - 2) * cbytes)
    root = f.read(cbytes)

    files = {}
    lfn_parts = []
    for off in range(0, len(root), 32):
        ent = root[off : off + 32]
        if ent[0] == 0x00:
            break
        if ent[0] == 0xE5:
            lfn_parts = []
            continue
        attr = ent[11]
        if attr == 0x0F:
            raw_u = ent[1:11] + ent[14:26] + ent[28:32]
            lfn_parts.insert(0, raw_u)
            continue
        if attr & 0x08:  # volume label
            lfn_parts = []
            continue
        if lfn_parts:
            name = b"".join(lfn_parts).decode("utf-16-le").split("\x00")[0]
            lfn_parts = []
        else:
            b = ent[0:8].decode("ascii").rstrip()
            e = ent[8:11].decode("ascii").rstrip()
            name = f"{b}.{e}" if e else b
        hi = struct.unpack_from("<H", ent, 20)[0]
        lo = struct.unpack_from("<H", ent, 26)[0]
        size = struct.unpack_from("<I", ent, 28)[0]
        files[name] = read_chain((hi << 16) | lo, size)

for req in ("snx_autorun.sh", "ENABLE_CUSTOM_BOOT", "ENABLE_TEST_BOOT", "wifi.txt.example"):
    assert req in files, f"Missing {req} in FAT32 root (found: {list(files.keys())})"
expected_bytes = open(expected_autorun, "rb").read()
assert files["snx_autorun.sh"] == expected_bytes, "snx_autorun.sh content mismatch in FAT32"
PYEOF
echo "  [PASS] Partition 1 FAT32 passed fsck.vfat -n and LFN content check"

# 3. Extract and check Partition 2 (ext2)
P2="$WORK/p2.ext2"
dd if="$RAW_IMG" of="$P2" bs=512 skip=133120 count=131072 status=none
e2fsck -fn "$P2" >/dev/null

for path in /pivot_boot.sh /etc/init.d/rcS /etc/scripts/01-network /usr/bin/snx_rtsp_server_auth /usr/bin/fang-hwmon /usr/bin/fang-update; do
    stat_out="$(debugfs -R "stat $path" "$P2" 2>/dev/null)"
    echo "$stat_out" | grep -q "User:[[:space:]]*0[[:space:]]*Group:[[:space:]]*0"
done

# Verify symlinks and hardened permissions
debugfs -R "stat /var/run" "$P2" 2>/dev/null | grep -q "/tmp/run"
debugfs -R "stat /media/mmcblk0p2/data" "$P2" 2>/dev/null | grep -q "Fast link dest: \"/\""
debugfs -R "stat /etc/shadow" "$P2" 2>/dev/null | grep -q "Mode:  0600"
debugfs -R "stat /etc/wpa_supplicant.conf" "$P2" 2>/dev/null | grep -q "Mode:  0600"
debugfs -R "stat /etc/scripts/10-telnetd" "$P2" 2>/dev/null | grep -q "Mode:  0644"
debugfs -R "stat /etc/scripts/12-ftpd" "$P2" 2>/dev/null | grep -q "Mode:  0644"
debugfs -R "cat /etc/wpa_supplicant.conf" "$P2" 2>/dev/null | grep -q "YOUR_WIFI_SSID"
echo "  [PASS] Partition 2 ext2 passed e2fsck -fn, root:root, symlinks, 0600/0644 modes, and clean Wi-Fi placeholder"

echo "[SUCCESS] All prebuilt MicroSD image tests passed!"
