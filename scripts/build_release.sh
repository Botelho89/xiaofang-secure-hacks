#!/usr/bin/env bash
# ==============================================================================
# build_release.sh - Build a verified XiaoFang Secure OS MicroSD update archive
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
OVERLAY_DIR="$PROJECT_ROOT/custom_os/rootfs_overlay"
BOOT_DIR="$PROJECT_ROOT/custom_os/boot"
OUT_DIR="$PROJECT_ROOT/build/releases"

if [ ! -d "$OVERLAY_DIR" ] || [ ! -d "$BOOT_DIR" ]; then
    echo "[-] Error: custom_os/rootfs_overlay or custom_os/boot not found." >&2
    exit 1
fi

BASE_VER="$(sed -n 's/^VERSION_ID="\([^"]*\)"/\1/p' "$OVERLAY_DIR/etc/os-release" 2>/dev/null | head -n 1)"
BASE_VER="${BASE_VER:-1.0}"
GIT_COMMIT="$(git -C "$PROJECT_ROOT" rev-parse HEAD 2>/dev/null || echo "unknown")"
GIT_SHORT="$(git -C "$PROJECT_ROOT" rev-parse --short HEAD 2>/dev/null || echo "nogit")"

RAW_VER="${1:-${VERSION:-${BASE_VER}+${GIT_SHORT}}}"
REL_VER="$(printf '%s' "$RAW_VER" | tr -cd 'a-zA-Z0-9._+-')"
if [ -z "$REL_VER" ]; then
    echo "[-] Error: invalid release version '$RAW_VER'." >&2
    exit 1
fi

mkdir -p "$OUT_DIR"
OUT_FILE="$OUT_DIR/xiaofang-os-${REL_VER}.tar.gz"

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

mkdir -p \
    "$STAGE/rootfs/etc/init.d" \
    "$STAGE/rootfs/etc/scripts" \
    "$STAGE/rootfs/usr/bin" \
    "$STAGE/rootfs/www/cgi-bin" \
    "$STAGE/boot"

# 1. Copy updatable rootfs files (user configs, secrets, base libs and modules are excluded)
cp "$OVERLAY_DIR/etc/init.d/rcS" "$STAGE/rootfs/etc/init.d/rcS"
for f in inittab issue udhcpd.conf wpa_ap.conf; do
    cp "$OVERLAY_DIR/etc/$f" "$STAGE/rootfs/etc/$f"
done

cat << EOF > "$STAGE/rootfs/etc/os-release"
NAME="XiaoFang Secure OS"
VERSION="${REL_VER} (3.0.3.56)"
ID="xiaofang"
VERSION_ID="${REL_VER}"
PRETTY_NAME="XiaoFang Secure OS v${REL_VER} (Sonix SN98600)"
HOME_URL="https://github.com/Botelho89/xiaofang-secure-hacks"
EOF

cp "$OVERLAY_DIR"/etc/scripts/* "$STAGE/rootfs/etc/scripts/"

for bin in snx_rtsp_server_auth snx_snapshot audio_diag fang-boot-diag fang-hwmon fang-ir-control fang-isp-apply fang-led fang-update; do
    if [ ! -f "$OVERLAY_DIR/usr/bin/$bin" ]; then
        echo "[-] Error: missing required binary/script '$OVERLAY_DIR/usr/bin/$bin'." >&2
        exit 1
    fi
    cp "$OVERLAY_DIR/usr/bin/$bin" "$STAGE/rootfs/usr/bin/$bin"
done

cp "$OVERLAY_DIR/www/index.html" "$STAGE/rootfs/www/index.html"
cp "$OVERLAY_DIR"/www/cgi-bin/* "$STAGE/rootfs/www/cgi-bin/"

# 2. Copy boot scripts
cp "$BOOT_DIR/pivot_boot.sh" "$STAGE/boot/pivot_boot.sh"
cp "$BOOT_DIR/snx_autorun.sh" "$STAGE/boot/snx_autorun.sh"

# 3. Validate shell scripts and ARMv5 ELF binaries before packing
for s in \
    "$STAGE/rootfs/etc/init.d/rcS" \
    "$STAGE/rootfs"/etc/scripts/* \
    "$STAGE/rootfs"/usr/bin/fang-* \
    "$STAGE/rootfs"/www/cgi-bin/* \
    "$STAGE/boot/pivot_boot.sh" \
    "$STAGE/boot/snx_autorun.sh"; do
    case "$s" in
        *.html|*/fang-hwmon) continue ;;
    esac
    sh -n "$s"
done

for elf in snx_rtsp_server_auth snx_snapshot audio_diag fang-hwmon; do
    info="$(file "$STAGE/rootfs/usr/bin/$elf")"
    if ! printf '%s' "$info" | grep -q "ELF 32-bit LSB.*ARM" || ! printf '%s' "$info" | grep -q "stripped"; then
        echo "[-] Error: '$elf' is not a stripped 32-bit ARM LSB ELF: $info" >&2
        exit 1
    fi
done

# 4. Generate deterministic SHA1SUMS (BusyBox 1.22 provides sha1sum, not sha256sum)
PAYLOAD_FILES="$(cd "$STAGE" && find rootfs boot -type f | LC_ALL=C sort)"
(
    cd "$STAGE"
    printf '%s\n' "$PAYLOAD_FILES" | xargs sha1sum > SHA1SUMS
)
FILE_COUNT="$(printf '%s\n' "$PAYLOAD_FILES" | wc -l | tr -d ' ')"

cat << EOF > "$STAGE/MANIFEST"
FORMAT=1
VERSION=${REL_VER}
BUILD_DATE=$(date -u '+%Y-%m-%dT%H:%M:%SZ')
GIT_COMMIT=${GIT_COMMIT}
ARCH=armv5tejl
PAYLOAD_FILES=${FILE_COUNT}
EOF

tar --format=ustar --owner=0 --group=0 --numeric-owner -C "$STAGE" -czf "$OUT_FILE" MANIFEST SHA1SUMS rootfs boot

SIZE_BYTES="$(wc -c < "$OUT_FILE" | tr -d ' ')"
SHA1_HASH="$(sha1sum "$OUT_FILE" | awk '{print $1}')"

echo "[+] Release archive built successfully:"
echo "    File:    $OUT_FILE"
echo "    Version: $REL_VER"
echo "    Files:   $FILE_COUNT"
echo "    Size:    $SIZE_BYTES bytes"
echo "    SHA1:    $SHA1_HASH"
