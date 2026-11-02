#!/bin/bash
# ==============================================================================
# XiaoFang Secure OS - Buildroot LTS Setup Automation
# ==============================================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_PROJECT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILDROOT_DIR="$ROOT_PROJECT/custom_os/buildroot"
BUILDROOT_TAR="buildroot-2024.02.8.tar.xz"
BUILDROOT_URL="https://buildroot.org/downloads/$BUILDROOT_TAR"
DEFCONFIG_SRC="$ROOT_PROJECT/custom_os/buildroot_configs/xiaofang_sn98600_defconfig"

echo "=========================================================="
echo " Setting up Buildroot Environment for XiaoFang SN98600    "
echo "=========================================================="

# 1. Check essential build dependencies on host system
echo "[+] Checking essential build dependencies on host..."
MISSING_PKGS=""
for pkg in make gcc g++ rsync sed bison flex libncurses-dev; do
    if ! dpkg -s $pkg >/dev/null 2>&1 && ! command -v $pkg >/dev/null 2>&1; then
        MISSING_PKGS="$MISSING_PKGS $pkg"
    fi
done

if [ -n "$MISSING_PKGS" ]; then
    echo "[-] Warning: Packages may be missing for Buildroot:$MISSING_PKGS"
    echo "    Suggested: sudo apt install -y build-essential libncurses5-dev rsync git"
fi

# 2. Download Buildroot LTS if not already present
if [ ! -d "$BUILDROOT_DIR" ]; then
    echo "[+] Downloading Buildroot 2024.02 LTS..."
    cd "$ROOT_PROJECT/custom_os"
    if [ ! -f "$BUILDROOT_TAR" ]; then
        wget -c "$BUILDROOT_URL"
    fi
    echo "[+] Extracting $BUILDROOT_TAR..."
    tar -xf "$BUILDROOT_TAR"
    mv "buildroot-2024.02.8" "buildroot"
    rm -f "$BUILDROOT_TAR"
    echo "[+] Buildroot extracted to $BUILDROOT_DIR."
else
    echo "[+] Buildroot already present in $BUILDROOT_DIR."
fi

# 3. Apply XiaoFang board defconfig
echo "[+] Applying xiaofang_sn98600_defconfig..."
cp "$DEFCONFIG_SRC" "$BUILDROOT_DIR/configs/xiaofang_sn98600_defconfig"
cd "$BUILDROOT_DIR"
make xiaofang_sn98600_defconfig

echo "=========================================================="
echo " Buildroot environment ready!"
echo " To compile the root filesystem:"
echo "   cd custom_os/buildroot && make -j\$(nproc)"
echo "=========================================================="

