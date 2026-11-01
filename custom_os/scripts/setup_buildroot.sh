#!/bin/bash
# ==============================================================================
# XiaoFang Secure OS - Automação do Ambiente Buildroot (LTS)
# ==============================================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_PROJECT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILDROOT_DIR="$ROOT_PROJECT/custom_os/buildroot"
BUILDROOT_TAR="buildroot-2024.02.8.tar.xz"
BUILDROOT_URL="https://buildroot.org/downloads/$BUILDROOT_TAR"
DEFCONFIG_SRC="$ROOT_PROJECT/custom_os/buildroot_configs/xiaofang_sn98600_defconfig"

echo "=========================================================="
echo " Configurando Ambiente Buildroot para XiaoFang SN98600    "
echo "=========================================================="

# 1. Verifica dependências de compilação essenciais na máquina host
echo "[+] Verificando ferramentas essenciais no sistema host..."
MISSING_PKGS=""
for pkg in make gcc g++ rsync sed bison flex libncurses-dev; do
    if ! dpkg -s $pkg >/dev/null 2>&1 && ! which $pkg >/dev/null 2>&1; then
        MISSING_PKGS="$MISSING_PKGS $pkg"
    fi
done

if [ -n "$MISSING_PKGS" ]; then
    echo "[-] Alerta: Alguns pacotes podem estar faltando para o Buildroot:$MISSING_PKGS"
    echo "    Recomendado: sudo apt install -y build-essential libncurses5-dev rsync git"
fi

# 2. Download do Buildroot LTS se ainda não existir
if [ ! -d "$BUILDROOT_DIR" ]; then
    echo "[+] Baixando Buildroot 2024.02 LTS..."
    cd "$ROOT_PROJECT/custom_os"
    if [ ! -f "$BUILDROOT_TAR" ]; then
        wget -c "$BUILDROOT_URL"
    fi
    echo "[+] Extraindo $BUILDROOT_TAR..."
    tar -xf "$BUILDROOT_TAR"
    mv "buildroot-2024.02.8" "buildroot"
    rm -f "$BUILDROOT_TAR"
    echo "[+] Buildroot extraído em $BUILDROOT_DIR."
else
    echo "[+] Buildroot já presente em $BUILDROOT_DIR."
fi

# 3. Aplicar a configuração do XiaoFang
echo "[+] Aplicando xiaofang_sn98600_defconfig..."
cp "$DEFCONFIG_SRC" "$BUILDROOT_DIR/configs/xiaofang_sn98600_defconfig"
cd "$BUILDROOT_DIR"
make xiaofang_sn98600_defconfig

echo "=========================================================="
echo " Ambiente Buildroot pronto!"
echo " Para compilar a raiz do sistema:"
echo "   cd custom_os/buildroot && make -j\$(nproc)"
echo "=========================================================="

