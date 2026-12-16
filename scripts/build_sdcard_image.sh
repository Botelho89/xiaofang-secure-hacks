#!/usr/bin/env bash
# ==============================================================================
# build_sdcard_image.sh - Rootless Prebuilt MicroSD Image Builder (TASK-007)
# ==============================================================================
# Builds a ready-to-flash .img.gz for Windows/macOS/Linux users (balenaEtcher,
# Raspberry Pi Imager, Rufus, dd) without requiring root/sudo or loop devices.
#
# Layout (install mode, 129 MiB raw -> ~5-6 MiB .img.gz):
#   MBR (msdos):
#     p1: 1 MiB .. 65 MiB   (64 MiB, FAT32 LBA, label FANG_BOOT)
#     p2: 65 MiB .. 129 MiB (64 MiB, ext2,      label FANG_ROOTFS)
#
# Layout (--recovery mode, 65 MiB raw):
#   MBR (msdos):
#     p1: 1 MiB .. 65 MiB   (64 MiB, FAT32 LBA, label FANG_RECOV, FIRMWARE_660R.bin)
#
# Usage:
#   ./scripts/build_sdcard_image.sh [version]
#   ./scripts/build_sdcard_image.sh --recovery
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BOOT_SRC="$PROJECT_ROOT/custom_os/boot"
OVERLAY_SRC="$PROJECT_ROOT/custom_os/rootfs_overlay"
RECOVERY_BIN="$PROJECT_ROOT/stock_firmware/downgrade_recovery/FIRMWARE_660R.bin"
OUT_DIR="$PROJECT_ROOT/build/images"

MODE="os"
VERSION=""

usage() {
    cat << EOF
XiaoFang Secure OS - Rootless Prebuilt MicroSD Image Builder

Usage:
  $0 [version]          Build prebuilt XiaoFang Secure OS image (.img.gz)
  $0 --recovery         Build stock 3.0.3.56 downgrade/recovery image (.img.gz)
  $0 -h | --help        Show this help message

Modes:
  (default)   Builds a 129 MiB MBR image (~4 MB .img.gz) in build/images/ with:
                p1 (64 MiB FAT32, FANG_BOOT) + p2 (64 MiB ext2, FANG_ROOTFS).
              Ready to flash on Windows/macOS/Linux with balenaEtcher or
              Raspberry Pi Imager. No root/sudo required.

  --recovery  Builds a 65 MiB MBR image (~9.6 MB .img.gz) containing only
              FIRMWARE_660R.bin (stock 3.0.3.56) for cameras whose stock
              firmware is newer than 3.0.3.56 and ignores snx_autorun.sh.
EOF
}

while [ "$#" -gt 0 ]; do
    case "$1" in
        --recovery) MODE="recovery"; shift ;;
        -h|--help)  usage; exit 0 ;;
        *)          VERSION="$1"; shift ;;
    esac
done

for tool in sfdisk mkfs.vfat fsck.vfat truncate dd gzip sha256sum python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "[-] Missing required host tool: $tool" >&2
        exit 1
    fi
done
if [ "$MODE" = "os" ]; then
    for tool in mke2fs e2fsck; do
        if ! command -v "$tool" >/dev/null 2>&1; then
            echo "[-] Missing required host tool: $tool" >&2
            exit 1
        fi
    done
fi

if [ -z "$VERSION" ]; then
    GIT_SHA="$(git -C "$PROJECT_ROOT" rev-parse --short HEAD 2>/dev/null || echo 'dev')"
    VERSION="1.0+${GIT_SHA}"
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/fang-img.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

# Populate a FAT32 filesystem image without mounting (uses mcopy if available,
# otherwise a pure-Python FAT32 LFN writer validated afterwards with fsck.vfat).
populate_fat32() {
    local fat_img="$1"
    local src_dir="$2"

    if command -v mcopy >/dev/null 2>&1; then
        MTOOLS_SKIP_CHECK=1 mcopy -i "$fat_img" "$src_dir"/* ::/
        return 0
    fi

    python3 - "$fat_img" "$src_dir" << 'PYEOF'
import os, struct, sys

fat_path, src_dir = sys.argv[1], sys.argv[2]

def lfn_checksum(short_name11: bytes) -> int:
    s = 0
    for b in short_name11:
        s = (((s & 1) << 7) + (s >> 1) + b) & 0xFF
    return s

def make_short_name(name: str, used: set) -> bytes:
    base, dot, ext = name.partition(".")
    if "." in name:
        idx = name.rfind(".")
        base, ext = name[:idx], name[idx + 1:]
    else:
        base, ext = name, ""
    clean_b = "".join(c for c in base.upper() if c.isalnum() or c in "_-$!#%&'()@^`{}")
    clean_e = "".join(c for c in ext.upper() if c.isalnum() or c in "_-$!#%&'()@^`{}")[:3]
    if not clean_b:
        clean_b = "FILE"
    needs_tilde = (len(base) > 8 or len(ext) > 3 or base != clean_b or ext != clean_e or " " in name)
    if not needs_tilde:
        cand = (clean_b.ljust(8) + clean_e.ljust(3)).encode("ascii")
        if cand not in used:
            used.add(cand)
            return cand
    for n in range(1, 9999):
        suf = f"~{n}"
        b8 = (clean_b[: 8 - len(suf)] + suf).ljust(8)
        cand = (b8 + clean_e.ljust(3)).encode("ascii")
        if cand not in used:
            used.add(cand)
            return cand
    raise RuntimeError(f"Could not generate 8.3 name for {name}")

def build_lfn_entries(long_name: str, short11: bytes) -> list:
    chk = lfn_checksum(short11)
    u = long_name.encode("utf-16-le") + b"\x00\x00"
    rem = len(u) % 26
    if rem:
        u += b"\xff" * (26 - rem)
    chunks = [u[i : i + 26] for i in range(0, len(u), 26)]
    entries = []
    total = len(chunks)
    for idx in range(total, 0, -1):
        c = chunks[idx - 1]
        seq = idx | (0x40 if idx == total else 0x00)
        ent = struct.pack("<B10sBBB12sH4s", seq, c[0:10], 0x0F, 0, chk, c[10:22], 0, c[22:26])
        entries.append(ent)
    return entries

with open(fat_path, "r+b") as f:
    bpb = f.read(512)
    bps = struct.unpack_from("<H", bpb, 11)[0]
    spc = bpb[13]
    rsvd = struct.unpack_from("<H", bpb, 14)[0]
    nfats = bpb[16]
    spf = struct.unpack_from("<I", bpb, 36)[0]
    root_clus = struct.unpack_from("<I", bpb, 44)[0]
    fsinfo_sec = struct.unpack_from("<H", bpb, 48)[0]

    cluster_bytes = bps * spc
    fat_offset = rsvd * bps
    data_offset = (rsvd + nfats * spf) * bps

    # Read FAT1
    f.seek(fat_offset)
    fat = bytearray(f.read(spf * bps))
    total_fat_entries = len(fat) // 4

    def get_fat(c):
        return struct.unpack_from("<I", fat, c * 4)[0] & 0x0FFFFFFF

    def set_fat(c, val):
        cur = struct.unpack_from("<I", fat, c * 4)[0] & 0xF0000000
        struct.pack_into("<I", fat, c * 4, cur | (val & 0x0FFFFFFF))

    next_free = 3
    def alloc_cluster():
        global next_free
        while next_free < total_fat_entries:
            if get_fat(next_free) == 0:
                c = next_free
                next_free += 1
                set_fat(c, 0x0FFFFFFF)
                return c
            next_free += 1
        raise RuntimeError("FAT32 image out of free clusters")

    def clus_off(c):
        return data_offset + (c - 2) * cluster_bytes

    # Read existing root directory entries (e.g. volume label)
    f.seek(clus_off(root_clus))
    root_buf = bytearray(f.read(cluster_bytes))
    dir_entries = []
    for off in range(0, len(root_buf), 32):
        ent = bytes(root_buf[off : off + 32])
        if ent[0] == 0x00:
            break
        dir_entries.append(ent)

    used_short = set()
    for fname in sorted(os.listdir(src_dir)):
        fpath = os.path.join(src_dir, fname)
        if not os.path.isfile(fpath):
            continue
        data = open(fpath, "rb").read()
        size = len(data)
        first_clus = 0
        if size > 0:
            nclus = (size + cluster_bytes - 1) // cluster_bytes
            chain = [alloc_cluster() for _ in range(nclus)]
            for i in range(nclus - 1):
                set_fat(chain[i], chain[i + 1])
            set_fat(chain[-1], 0x0FFFFFFF)
            first_clus = chain[0]
            for i, c in enumerate(chain):
                chunk = data[i * cluster_bytes : (i + 1) * cluster_bytes]
                if len(chunk) < cluster_bytes:
                    chunk = chunk + b"\x00" * (cluster_bytes - len(chunk))
                f.seek(clus_off(c))
                f.write(chunk)

        short11 = make_short_name(fname, used_short)
        needs_lfn = (short11.decode("ascii").rstrip() != fname.upper()) or (fname != fname.upper()) or len(fname) > 12
        if needs_lfn:
            dir_entries.extend(build_lfn_entries(fname, short11))

        # Fixed deterministic DOS timestamp (2026-01-01 00:00:00)
        dos_time = 0
        dos_date = ((2026 - 1980) << 9) | (1 << 5) | 1
        ent = struct.pack(
            "<11sBBBHHHHHHHL",
            short11, 0x20, 0, 0,
            dos_time, dos_date, dos_date,
            (first_clus >> 16) & 0xFFFF,
            dos_time, dos_date,
            first_clus & 0xFFFF,
            size,
        )
        dir_entries.append(ent)

    # Write root directory back (supports up to 1 cluster = 16-64 entries easily)
    raw_root = b"".join(dir_entries)
    if len(raw_root) + 32 > cluster_bytes:
        raise RuntimeError("Root directory exceeds 1 cluster")
    raw_root = raw_root + b"\x00" * (cluster_bytes - len(raw_root))
    f.seek(clus_off(root_clus))
    f.write(raw_root)

    # Write FAT1 and FAT2
    for i in range(nfats):
        f.seek(fat_offset + i * spf * bps)
        f.write(fat)

    # Invalidate FSInfo free-cluster hint so fsck.vfat / kernel stays clean
    if fsinfo_sec > 0:
        f.seek(fsinfo_sec * bps)
        fsi = bytearray(f.read(512))
        if fsi[0:4] == b"RRaA" and fsi[484:488] == b"rrAa":
            struct.pack_into("<I", fsi, 488, 0xFFFFFFFF)
            struct.pack_into("<I", fsi, 492, 0xFFFFFFFF)
            f.seek(fsinfo_sec * bps)
            f.write(fsi)
PYEOF
}

mkdir -p "$OUT_DIR"

# ------------------------------------------------------------------------------
# Recovery mode: single 64 MiB FAT32 partition with FIRMWARE_660R.bin
# ------------------------------------------------------------------------------
if [ "$MODE" = "recovery" ]; then
    if [ ! -f "$RECOVERY_BIN" ]; then
        echo "[-] Error: recovery firmware not found at $RECOVERY_BIN" >&2
        exit 1
    fi
    STAGE_P1="$WORK/p1"
    mkdir -p "$STAGE_P1"
    cp "$RECOVERY_BIN" "$STAGE_P1/FIRMWARE_660R.bin"

    P1_IMG="$WORK/p1.vfat"
    truncate -s 64M "$P1_IMG"
    mkfs.vfat -F 32 -n "FANG_RECOV" "$P1_IMG" >/dev/null
    populate_fat32 "$P1_IMG" "$STAGE_P1"
    fsck.vfat -n "$P1_IMG" >/dev/null

    OUT_IMG="$OUT_DIR/xiaofang-recovery-3.0.3.56.img"
    rm -f "$OUT_IMG" "${OUT_IMG}.gz" "${OUT_IMG}.gz.sha256"
    truncate -s 65M "$OUT_IMG"
    sfdisk --quiet "$OUT_IMG" << 'EOF'
label: dos
unit: sectors
start=2048, size=131072, type=c
EOF
    dd if="$P1_IMG" of="$OUT_IMG" bs=512 seek=2048 conv=notrunc status=none
    gzip -9 -c "$OUT_IMG" > "${OUT_IMG}.gz"
    (cd "$OUT_DIR" && sha256sum "$(basename "${OUT_IMG}.gz")" > "$(basename "${OUT_IMG}.gz").sha256")
    rm -f "$OUT_IMG"
    echo "[+] Built recovery image: ${OUT_IMG}.gz ($(ls -lh "${OUT_IMG}.gz" | awk '{print $5}'))"
    exit 0
fi

# ------------------------------------------------------------------------------
# Install mode: 129 MiB MBR image (p1: 64 MiB FAT32 + p2: 64 MiB ext2)
# ------------------------------------------------------------------------------
echo "=================================================================="
echo "  XiaoFang Secure OS - Prebuilt MicroSD Image Builder ($VERSION)"
echo "=================================================================="

STAGE_P1="$WORK/p1"
STAGE_P2="$WORK/p2"
mkdir -p "$STAGE_P1" "$STAGE_P2"

# 1. Populate Partition 1 staging (FANG_BOOT)
echo "[*] Staging Partition 1 (FANG_BOOT, 64 MiB FAT32)..."
cp "$BOOT_SRC/snx_autorun.sh" "$STAGE_P1/snx_autorun.sh"
[ -f "$BOOT_SRC/wifi.txt.example" ] && cp "$BOOT_SRC/wifi.txt.example" "$STAGE_P1/wifi.txt.example"
: > "$STAGE_P1/ENABLE_CUSTOM_BOOT"
: > "$STAGE_P1/ENABLE_TEST_BOOT"

P1_IMG="$WORK/p1.vfat"
truncate -s 64M "$P1_IMG"
mkfs.vfat -F 32 -n "FANG_BOOT" "$P1_IMG" >/dev/null
populate_fat32 "$P1_IMG" "$STAGE_P1"
fsck.vfat -n "$P1_IMG" >/dev/null
echo "[+] Partition 1 verified with fsck.vfat -n"

# 2. Populate Partition 2 staging (FANG_ROOTFS) — mirrors prepare_sdcard.sh
echo "[*] Staging Partition 2 (FANG_ROOTFS, 64 MiB ext2)..."
cp "$BOOT_SRC/pivot_boot.sh" "$STAGE_P2/pivot_boot.sh"
chmod 755 "$STAGE_P2/pivot_boot.sh"

mkdir -p "$STAGE_P2"/proc "$STAGE_P2"/sys "$STAGE_P2"/dev "$STAGE_P2"/tmp \
         "$STAGE_P2"/root "$STAGE_P2"/mnt "$STAGE_P2"/rom "$STAGE_P2"/usr/sbin \
         "$STAGE_P2"/var "$STAGE_P2"/var/lib
ln -sf /tmp/run  "$STAGE_P2/var/run"
ln -sf /tmp/log  "$STAGE_P2/var/log"
ln -sf /tmp/lock "$STAGE_P2/var/lock"
ln -sf /tmp/misc "$STAGE_P2/var/lib/misc"
chmod 1777 "$STAGE_P2/tmp"

cp -a "$OVERLAY_SRC"/. "$STAGE_P2"/

# Stamp version metadata into /etc/os-release
cat << EOF > "$STAGE_P2/etc/os-release"
NAME="XiaoFang Secure OS"
VERSION="${VERSION} (3.0.3.56)"
ID="xiaofang"
VERSION_ID="${VERSION}"
PRETTY_NAME="XiaoFang Secure OS v${VERSION} (Sonix SN98600)"
HOME_URL="https://github.com/Botelho89/xiaofang-secure-hacks"
EOF

# Never ship real Wi-Fi credentials in a prebuilt image; keep placeholder so first
# boot opens the XiaoFang-XXXX setup hotspot (or consumes wifi.txt on FANG_BOOT).
cat << 'EOF' > "$STAGE_P2/etc/wpa_supplicant.conf"
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1

network={
	ssid="YOUR_WIFI_SSID"
	psk="YOUR_WIFI_PASSWORD"
}
EOF

# Legacy path compatibility symlink (/media/mmcblk0p2/data -> /)
mkdir -p "$STAGE_P2/media/mmcblk0p2"
ln -sf / "$STAGE_P2/media/mmcblk0p2/data"

# Enforce exact security permissions (matching prepare_sdcard.sh)
chmod -R 755 "$STAGE_P2"/bin "$STAGE_P2"/sbin "$STAGE_P2"/usr/bin "$STAGE_P2"/usr/sbin \
             "$STAGE_P2"/lib "$STAGE_P2"/usr/lib "$STAGE_P2"/usr/share/udhcpc \
             "$STAGE_P2"/www "$STAGE_P2"/etc/scripts 2>/dev/null || true
chmod 644 "$STAGE_P2"/etc/scripts/10-telnetd "$STAGE_P2"/etc/scripts/12-ftpd 2>/dev/null || true
chmod 755 "$STAGE_P2"/etc/init.d/rcS "$STAGE_P2"/pivot_boot.sh
chmod 600 "$STAGE_P2"/etc/shadow "$STAGE_P2"/etc/wpa_supplicant.conf \
          "$STAGE_P2"/etc/camera.conf "$STAGE_P2"/etc/fang_web.conf \
          "$STAGE_P2"/etc/hostapd.conf 2>/dev/null || true

P2_IMG="$WORK/p2.ext2"
if [ "$(id -u)" -ne 0 ] && command -v unshare >/dev/null 2>&1 && unshare -r true 2>/dev/null; then
    unshare -r mke2fs -q -t ext2 -L "FANG_ROOTFS" -m 1 -d "$STAGE_P2" "$P2_IMG" 64M
elif [ "$(id -u)" -ne 0 ] && command -v fakeroot >/dev/null 2>&1; then
    fakeroot mke2fs -q -t ext2 -L "FANG_ROOTFS" -m 1 -d "$STAGE_P2" "$P2_IMG" 64M
else
    mke2fs -q -t ext2 -L "FANG_ROOTFS" -m 1 -E root_owner=0:0 -d "$STAGE_P2" "$P2_IMG" 64M
fi
e2fsck -fn "$P2_IMG" >/dev/null
echo "[+] Partition 2 verified with e2fsck -fn"

# 3. Assemble MBR disk image (1 MiB + 64 MiB + 64 MiB = 129 MiB)
OUT_IMG="$OUT_DIR/xiaofang-os-${VERSION}-sdcard.img"
rm -f "$OUT_IMG" "${OUT_IMG}.gz" "${OUT_IMG}.gz.sha256"

truncate -s 129M "$OUT_IMG"
sfdisk --quiet "$OUT_IMG" << 'EOF'
label: dos
unit: sectors
start=2048,   size=131072, type=c
start=133120, size=131072, type=83
EOF

dd if="$P1_IMG" of="$OUT_IMG" bs=512 seek=2048   conv=notrunc status=none
dd if="$P2_IMG" of="$OUT_IMG" bs=512 seek=133120 conv=notrunc status=none

echo "[*] Compressing image -> $(basename "${OUT_IMG}.gz")..."
gzip -9 -c "$OUT_IMG" > "${OUT_IMG}.gz"
(cd "$OUT_DIR" && sha256sum "$(basename "${OUT_IMG}.gz")" > "$(basename "${OUT_IMG}.gz").sha256")
rm -f "$OUT_IMG"

echo "=================================================================="
echo "[+] SUCCESS! Prebuilt MicroSD image ready:"
echo "    File:   ${OUT_IMG}.gz ($(ls -lh "${OUT_IMG}.gz" | awk '{print $5}'))"
echo "    SHA256: $(awk '{print $1}' "${OUT_IMG}.gz.sha256")"
echo ""
echo "Flash with balenaEtcher, Raspberry Pi Imager, Rufus, or:"
echo "    gunzip -c ${OUT_IMG}.gz | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync"
echo "=================================================================="
