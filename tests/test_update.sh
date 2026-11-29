#!/usr/bin/env bash
# ==============================================================================
# test_update.sh - Host verification for build_release.sh and fang-update
# ==============================================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
FANG_UPDATE="$PROJECT_ROOT/custom_os/rootfs_overlay/usr/bin/fang-update"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

echo "[TEST] Running release packager & fang-update transactional test suite..."

# 1. Build a real release tarball using a temporary version tag
REL_VER="9.9.9-test"
"$PROJECT_ROOT/scripts/build_release.sh" "$REL_VER" >/dev/null
PKG="$PROJECT_ROOT/build/releases/xiaofang-os-${REL_VER}.tar.gz"
trap 'rm -rf "$TMP" "$PKG"' EXIT

if [ ! -f "$PKG" ]; then
    echo "  [FAIL] Release package not created at $PKG"
    exit 1
fi
echo "  [PASS] Release package generated ($PKG)"

# 2. Prepare a mock rootfs + FAT32 boot directory
MOCK_ROOT="$TMP/mock_root"
MOCK_P1="$TMP/mock_p1"
mkdir -p "$MOCK_ROOT/etc/scripts" "$MOCK_ROOT/etc/init.d" "$MOCK_ROOT/usr/bin" "$MOCK_ROOT/www/cgi-bin" "$MOCK_ROOT/tmp" "$MOCK_P1"

echo 'VERSION_ID="1.0"' > "$MOCK_ROOT/etc/os-release"
echo 'SSID="MyHomeWiFi"' > "$MOCK_ROOT/etc/wpa_supplicant.conf"
echo 'DAY_BRIGHTNESS="77"' > "$MOCK_ROOT/etc/camera.conf"
echo '#!/bin/sh' > "$MOCK_ROOT/etc/scripts/10-telnetd"
chmod 644 "$MOCK_ROOT/etc/scripts/10-telnetd"
echo '#!/bin/sh' > "$MOCK_ROOT/etc/scripts/20-rtsp-server"
chmod 755 "$MOCK_ROOT/etc/scripts/20-rtsp-server"
echo '# old autorun' > "$MOCK_P1/snx_autorun.sh"

export ROOT_PREFIX="$MOCK_ROOT"
export BOOT_P1_DIR="$MOCK_P1"

# 3. Verify dry-run
VERIFY_OUT="$("$FANG_UPDATE" verify "$PKG")"
echo "$VERIFY_OUT" | grep -q "Target version  : ${REL_VER}" || { echo "  [FAIL] verify output missing version"; exit 1; }
echo "  [PASS] fang-update verify succeeded"

# 4. Apply update
APPLY_OUT="$("$FANG_UPDATE" apply "$PKG")"
echo "$APPLY_OUT" | grep -q "Update applied successfully: 1.0 -> ${REL_VER}" || { echo "  [FAIL] apply failed: $APPLY_OUT"; exit 1; }

grep -q 'SSID="MyHomeWiFi"' "$MOCK_ROOT/etc/wpa_supplicant.conf" || { echo "  [FAIL] wpa_supplicant.conf overwritten"; exit 1; }
grep -q 'DAY_BRIGHTNESS="77"' "$MOCK_ROOT/etc/camera.conf" || { echo "  [FAIL] camera.conf overwritten"; exit 1; }
[ ! -x "$MOCK_ROOT/etc/scripts/10-telnetd" ] || { echo "  [FAIL] 10-telnetd became executable"; exit 1; }
grep -q "VERSION_ID=\"${REL_VER}\"" "$MOCK_ROOT/etc/os-release" || { echo "  [FAIL] os-release not updated"; exit 1; }
[ -f "$MOCK_P1/snx_autorun.sh.prev" ] || { echo "  [FAIL] snx_autorun.sh.prev backup missing"; exit 1; }
echo "  [PASS] fang-update apply installed payload while preserving secrets and 644 modes"

# 5. Rollback
RB_OUT="$("$FANG_UPDATE" rollback)"
echo "$RB_OUT" | grep -q "Rollback completed: ${REL_VER} -> 1.0" || { echo "  [FAIL] rollback output unexpected: $RB_OUT"; exit 1; }
grep -q 'VERSION_ID="1.0"' "$MOCK_ROOT/etc/os-release" || { echo "  [FAIL] os-release not restored"; exit 1; }
grep -q '# old autorun' "$MOCK_P1/snx_autorun.sh" || { echo "  [FAIL] snx_autorun.sh not restored"; exit 1; }
echo "  [PASS] fang-update rollback restored previous versions cleanly"

# 6. Negative security checks
# 6a. Corrupted SHA1SUMS
BAD_WORK="$TMP/bad"
mkdir -p "$BAD_WORK/corrupt"
tar -xzf "$PKG" -C "$BAD_WORK/corrupt"
echo "corrupted" >> "$BAD_WORK/corrupt/rootfs/etc/issue"
tar --format=ustar -C "$BAD_WORK/corrupt" -czf "$TMP/corrupt.tar.gz" MANIFEST SHA1SUMS rootfs boot
if "$FANG_UPDATE" verify "$TMP/corrupt.tar.gz" >/dev/null 2>&1; then
    echo "  [FAIL] Corrupted SHA1 archive was accepted!"
    exit 1
fi
echo "  [PASS] Rejected archive with mismatched SHA1 checksum"

# 6b. Path traversal (../evil)
mkdir -p "$BAD_WORK/trav"
echo "evil" > "$BAD_WORK/evil"
(
    cd "$BAD_WORK"
    tar --format=ustar -czf "$TMP/trav.tar.gz" ../bad/evil 2>/dev/null || \
    python3 -c '
import tarfile, io
with tarfile.open("'"$TMP/trav.tar.gz"'", "w:gz") as tf:
    ti = tarfile.TarInfo("../evil")
    data = b"evil\n"
    ti.size = len(data)
    tf.addfile(ti, io.BytesIO(data))
'
)
if "$FANG_UPDATE" verify "$TMP/trav.tar.gz" >/dev/null 2>&1; then
    echo "  [FAIL] Path traversal archive was accepted!"
    exit 1
fi
echo "  [PASS] Rejected archive containing path traversal (..)"

# 6c. Symlink entry
python3 -c '
import tarfile
with tarfile.open("'"$TMP/sym.tar.gz"'", "w:gz") as tf:
    ti = tarfile.TarInfo("rootfs/etc/link")
    ti.type = tarfile.SYMTYPE
    ti.linkname = "/etc/shadow"
    tf.addfile(ti)
'
if "$FANG_UPDATE" verify "$TMP/sym.tar.gz" >/dev/null 2>&1; then
    echo "  [FAIL] Symlink archive was accepted!"
    exit 1
fi
echo "  [PASS] Rejected archive containing symlink"

# 6d. Protected path (rootfs/etc/camera.conf)
mkdir -p "$BAD_WORK/prot/rootfs/etc"
cp -r "$BAD_WORK/corrupt/MANIFEST" "$BAD_WORK/corrupt/SHA1SUMS" "$BAD_WORK/corrupt/boot" "$BAD_WORK/prot/"
cp -r "$BAD_WORK/corrupt/rootfs" "$BAD_WORK/prot/"
echo "pwned=1" > "$BAD_WORK/prot/rootfs/etc/camera.conf"
(cd "$BAD_WORK/prot" && find rootfs boot -type f | LC_ALL=C sort | xargs sha1sum > SHA1SUMS)
tar --format=ustar -C "$BAD_WORK/prot" -czf "$TMP/prot.tar.gz" MANIFEST SHA1SUMS rootfs boot
if "$FANG_UPDATE" verify "$TMP/prot.tar.gz" >/dev/null 2>&1; then
    echo "  [FAIL] Archive modifying protected camera.conf was accepted!"
    exit 1
fi
echo "  [PASS] Rejected archive targeting protected path (rootfs/etc/camera.conf)"

# 6e. Double-slash path bypass (rootfs/etc//camera.conf)
python3 -c '
import tarfile, io
with tarfile.open("'"$TMP/dblslash.tar.gz"'", "w:gz") as tf:
    ti = tarfile.TarInfo("rootfs/etc//camera.conf")
    data = b"pwned=1\n"
    ti.size = len(data)
    tf.addfile(ti, io.BytesIO(data))
'
if "$FANG_UPDATE" verify "$TMP/dblslash.tar.gz" >/dev/null 2>&1; then
    echo "  [FAIL] Double-slash path archive was accepted!"
    exit 1
fi
echo "  [PASS] Rejected archive with double-slash path (rootfs/etc//camera.conf)"

# 6f. Live symlink / bind path bypass (rootfs/media/mmcblk0p2/data/etc/shadow and rootfs/dev/mtd0)
for badpath in "rootfs/media/mmcblk0p2/data/etc/shadow" "rootfs/dev/mtd0"; do
    python3 -c '
import tarfile, io
with tarfile.open("'"$TMP/livepath.tar.gz"'", "w:gz") as tf:
    ti = tarfile.TarInfo("'"$badpath"'")
    data = b"x\n"
    ti.size = len(data)
    tf.addfile(ti, io.BytesIO(data))
'
    if "$FANG_UPDATE" verify "$TMP/livepath.tar.gz" >/dev/null 2>&1; then
        echo "  [FAIL] Archive targeting $badpath was accepted!"
        exit 1
    fi
done
echo "  [PASS] Rejected archives targeting rootfs/media/... and rootfs/dev/..."

# 6g. Hardlink entry (LNKTYPE)
python3 -c '
import tarfile
with tarfile.open("'"$TMP/hardlink.tar.gz"'", "w:gz") as tf:
    ti = tarfile.TarInfo("rootfs/etc/issue")
    ti.type = tarfile.LNKTYPE
    ti.linkname = "rootfs/etc/shadow"
    tf.addfile(ti)
'
if "$FANG_UPDATE" verify "$TMP/hardlink.tar.gz" >/dev/null 2>&1; then
    echo "  [FAIL] Hardlink archive was accepted!"
    exit 1
fi
echo "  [PASS] Rejected archive containing hardlink"

echo "[SUCCESS] All release packager and fang-update tests passed!"
