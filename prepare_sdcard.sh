#!/bin/bash
# ==============================================================================
# XiaoFang SD Card Provisioning Tool
# Formata e prepara um cartão microSD para a câmera Xiaomi XiaoFang (Sonix SN98600)
# ==============================================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
P1_SRC="$SCRIPT_DIR/sdcard/partition1_vfat"
P2_SRC="$SCRIPT_DIR/sdcard/partition2_ext2"

if [ "$(id -u)" -ne 0 ]; then
  echo "[-] Este script precisa ser executado como root (sudo)."
  echo "    Uso: sudo $0 /dev/sdX"
  exit 1
fi

TARGET_DEV="$1"

if [ -z "$TARGET_DEV" ]; then
  echo "=================================================================="
  echo "       XiaoFang SD Card Provisioner (Sonix SN98600)"
  echo "=================================================================="
  echo "Dispositivos de bloco detectados no sistema:"
  lsblk -d -o NAME,SIZE,MODEL,TRAN,TYPE | grep -E "disk|NAME"
  echo "------------------------------------------------------------------"
  echo "Uso: sudo $0 <dispositivo_do_cartao>"
  echo "Exemplo: sudo $0 /dev/sdb   (ou /dev/mmcblk0)"
  exit 1
fi

if [ ! -b "$TARGET_DEV" ]; then
  echo "[-] Erro: '$TARGET_DEV' não é um dispositivo de bloco válido!"
  exit 1
fi

# Proteção contra selecionar o disco do sistema
ROOT_DEV="$(findmnt -n -o SOURCE / | sed 's/[0-9p].*//')"
if [[ "$TARGET_DEV" == *"$ROOT_DEV"* ]]; then
  echo "[-] PERIGO: '$TARGET_DEV' parece ser o disco do seu sistema operacional raiz!"
  echo "    Abortando para evitar perda de dados."
  exit 1
fi

echo "=================================================================="
echo "                   ATENÇÃO - DESTRUIÇÃO DE DADOS                  "
echo "=================================================================="
echo "Dispositivo selecionado: $TARGET_DEV"
lsblk "$TARGET_DEV"
echo "------------------------------------------------------------------"
read -p "Todos os dados em $TARGET_DEV serão APAGADOS. Tem certeza? (digite 'sim'): " CONFIRM
if [ "$CONFIRM" != "sim" ]; then
  echo "[-] Operação cancelada pelo usuário."
  exit 0
fi

echo "[+] Desmontando partições existentes em $TARGET_DEV..."
for part in $(lsblk -ln -o PATH "$TARGET_DEV" | tail -n +2); do
  umount "$part" 2>/dev/null || true
done

echo "[+] Limpando tabela de partições antiga..."
wipefs -a "$TARGET_DEV" 2>/dev/null || dd if=/dev/zero of="$TARGET_DEV" bs=1M count=10 status=none

echo "[+] Criando nova tabela de partições MBR..."
# Partição 1: 512MB FAT32 (Boot / Firmware / Bootstrap / Web)
# Partição 2: Restante do cartão em ext2 (Data / Binários / Scripts)
parted -s "$TARGET_DEV" mklabel msdos
parted -s "$TARGET_DEV" mkpart primary fat32 1MiB 513MiB
parted -s "$TARGET_DEV" set 1 lba on
parted -s "$TARGET_DEV" mkpart primary ext2 513MiB 100%

sleep 2
partprobe "$TARGET_DEV" 2>/dev/null || true
sleep 1

# Detecta nomes das partições (/dev/sdb1 ou /dev/mmcblk0p1)
if [[ "$TARGET_DEV" =~ [0-9]$ ]]; then
  P1_DEV="${TARGET_DEV}p1"
  P2_DEV="${TARGET_DEV}p2"
else
  P1_DEV="${TARGET_DEV}1"
  P2_DEV="${TARGET_DEV}2"
fi

if [ ! -b "$P1_DEV" ] || [ ! -b "$P2_DEV" ]; then
  echo "[-] Erro: As partições $P1_DEV ou $P2_DEV não foram criadas corretamente."
  exit 1
fi

echo "[+] Formatando Partição 1 (FAT32) -> $P1_DEV..."
mkfs.vfat -F 32 -n "FANG_BOOT" "$P1_DEV"

echo "[+] Formatando Partição 2 (ext2) -> $P2_DEV..."
mkfs.ext2 -F -L "FANG_DATA" -m 1 "$P2_DEV"

MNT_P1="$(mktemp -d /tmp/fang_p1.XXXXXX)"
MNT_P2="$(mktemp -d /tmp/fang_p2.XXXXXX)"

cleanup() {
  echo "[+] Desmontando diretórios temporários..."
  sync
  umount "$MNT_P1" 2>/dev/null || true
  umount "$MNT_P2" 2>/dev/null || true
  rm -rf "$MNT_P1" "$MNT_P2"
}
trap cleanup EXIT

echo "[+] Montando partições temporariamente..."
mount "$P1_DEV" "$MNT_P1"
mount "$P2_DEV" "$MNT_P2"

echo "[+] Copiando arquivos da Partição 1 (Boot / Web / Firmware)..."
if [ -d "$P1_SRC" ]; then
  cp -a "$P1_SRC"/* "$MNT_P1"/
else
  echo "[-] Alerta: Diretório $P1_SRC não encontrado!"
fi

echo "[+] Copiando arquivos da Partição 2 (Data / Binários / Scripts)..."
if [ -d "$P2_SRC" ]; then
  cp -a "$P2_SRC"/* "$MNT_P2"/
else
  echo "[-] Alerta: Diretório $P2_SRC não encontrado!"
fi

echo "[+] Ajustando permissões essenciais..."
chmod -R 755 "$MNT_P1"/bootstrap 2>/dev/null || true
chmod 755 "$MNT_P1"/snx_autorun.sh 2>/dev/null || true
chmod -R 755 "$MNT_P2"/data/bin "$MNT_P2"/data/sbin "$MNT_P2"/data/usr "$MNT_P2"/data/etc/scripts 2>/dev/null || true
[ -f "$MNT_P2"/data/etc/wpa_supplicant.conf ] && chmod 600 "$MNT_P2"/data/etc/wpa_supplicant.conf

echo "[+] Sincronizando dados com o cartão microSD (isso pode levar alguns segundos)..."
sync

echo "=================================================================="
echo "          [SUCESSO] Cartão microSD preparado com sucesso!         "
echo "=================================================================="
echo "Próximos passos:"
echo "1. Se quiser configurar o Wi-Fi antes de ligar a câmera:"
echo "   Edite o arquivo: $P2_DEV montado -> data/etc/wpa_supplicant.conf"
echo "   (ou configure pela aba 'Rede Wi-Fi' no painel web da câmera)."
echo "2. Ejete o cartão com segurança."
echo "3. Insira na Xiaomi XiaoFang e ligue na tomada."
echo "4. O sistema carregará com o novo painel seguro na porta 80 e RTSP na 554."
echo "=================================================================="
