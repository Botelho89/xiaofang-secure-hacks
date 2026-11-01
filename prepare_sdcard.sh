#!/bin/bash
# ==============================================================================
# XiaoFang SD Card Provisioning Tool
# Formata e prepara um cartão microSD para a câmera Xiaomi XiaoFang (Sonix SN98600)
# ==============================================================================

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BOOT_SRC="$SCRIPT_DIR/custom_os/boot"
OVERLAY_SRC="$SCRIPT_DIR/custom_os/rootfs_overlay"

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

echo ""
echo "=================================================================="
echo "          CONFIGURAÇÃO DE REDE WI-FI (OPCIONAL)                   "
echo "=================================================================="
echo "Se a câmera já foi pareada no aplicativo Mi Home, ela herdará a"
echo "rede Wi-Fi automaticamente da memória interna."
echo "Caso contrário, informe o SSID e a senha agora para que o cartão"
echo "já seja gravado pronto para conectar no seu roteador."
echo "------------------------------------------------------------------"
read -p "Deseja pré-configurar o Wi-Fi agora no cartão? (S/n): " CFG_WIFI
CFG_WIFI="${CFG_WIFI:-S}"

WIFI_SSID=""
WIFI_PASS=""
if [ "$CFG_WIFI" = "s" ] || [ "$CFG_WIFI" = "S" ] || [ "$CFG_WIFI" = "sim" ] || [ "$CFG_WIFI" = "SIM" ]; then
  read -p "  -> Digite o nome da rede Wi-Fi (SSID): " WIFI_SSID
  read -s -p "  -> Digite a senha do Wi-Fi (deixe em branco se aberta): " WIFI_PASS
  echo ""
  # Limpa aspas ou espaços acidentais nas pontas
  WIFI_SSID="$(echo "$WIFI_SSID" | tr -d '"\r\n' | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"
  WIFI_PASS="$(echo "$WIFI_PASS" | tr -d '"\r\n')"
  if [ -n "$WIFI_SSID" ]; then
    echo "[+] Wi-Fi registrado: SSID '$WIFI_SSID'"
  fi
fi

echo "[+] Desmontando partições existentes em $TARGET_DEV..."
for part in $(lsblk -ln -o PATH "$TARGET_DEV" | tail -n +2); do
  umount "$part" 2>/dev/null || true
done

echo "[+] Limpando tabela de partições antiga..."
wipefs -a "$TARGET_DEV" 2>/dev/null || dd if=/dev/zero of="$TARGET_DEV" bs=1M count=10 status=none

echo "[+] Criando nova tabela de partições MBR..."
# Partição 1: 256MB FAT32 (Boot / Firmware / Gatilho Seguro)
# Partição 2: Restante do cartão em ext2 (Novo SO / Rootfs Overlay)
parted -s "$TARGET_DEV" mklabel msdos
parted -s "$TARGET_DEV" mkpart primary fat32 1MiB 257MiB
parted -s "$TARGET_DEV" set 1 lba on
parted -s "$TARGET_DEV" mkpart primary ext2 257MiB 100%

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
mkfs.ext2 -F -L "FANG_ROOTFS" -m 1 "$P2_DEV"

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

echo "[+] Copiando arquivos da Partição 1 (Boot / Gatilho de Inicialização)..."
if [ -d "$BOOT_SRC" ]; then
  # FAT32 não suporta permissões POSIX/chown; usar cp normal sem tentar preservar dono
  cp "$BOOT_SRC/snx_autorun.sh" "$MNT_P1"/
  [ -f "$BOOT_SRC/wifi.txt.example" ] && cp "$BOOT_SRC/wifi.txt.example" "$MNT_P1"/
fi
touch "$MNT_P1/ENABLE_CUSTOM_BOOT" "$MNT_P1/ENABLE_TEST_BOOT"

# Se o usuário informou o Wi-Fi interativamente, aplica na Partição 1 e na Partição 2
if [ -n "$WIFI_SSID" ]; then
  echo "[+] Gravando credenciais Wi-Fi fornecidas..."
  cat << EOF > "$MNT_P1/wifi.txt"
ssid=${WIFI_SSID}
password=${WIFI_PASS}
EOF
fi

echo "[+] Instalando script de transição (pivot_boot) na Partição 2..."
if [ -f "$BOOT_SRC/pivot_boot.sh" ]; then
  cp "$BOOT_SRC/pivot_boot.sh" "$MNT_P2/pivot_boot.sh"
  chmod 755 "$MNT_P2/pivot_boot.sh"
fi

echo "[+] Criando diretórios padrão de sistema e redirecionando logs transitórios para RAM..."
mkdir -p "$MNT_P2"/proc "$MNT_P2"/sys "$MNT_P2"/dev "$MNT_P2"/tmp "$MNT_P2"/root "$MNT_P2"/mnt "$MNT_P2"/rom "$MNT_P2"/usr/sbin "$MNT_P2"/var "$MNT_P2"/var/lib
ln -sf /tmp/run "$MNT_P2"/var/run
ln -sf /tmp/log "$MNT_P2"/var/log
ln -sf /tmp/lock "$MNT_P2"/var/lock
ln -sf /tmp/misc "$MNT_P2"/var/lib/misc
chmod 1777 "$MNT_P2"/tmp

echo "[+] Copiando arquivos base do XiaoFang Secure OS (RootFS Overlay)..."
if [ -d "$OVERLAY_SRC" ]; then
  cp -a "$OVERLAY_SRC"/. "$MNT_P2"/
fi

# Aplica credenciais no wpa_supplicant.conf se informado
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

# Cria compatibilidade para caminhos legados (/media/mmcblk0p2/data/...)
mkdir -p "$MNT_P2/media/mmcblk0p2" 2>/dev/null || true
ln -sf / "$MNT_P2/media/mmcblk0p2/data" 2>/dev/null || true

echo "[+] Ajustando permissões essenciais de execução e segurança..."
chmod 755 "$MNT_P1/snx_autorun.sh" 2>/dev/null || true
chown -R 0:0 "$MNT_P2" 2>/dev/null || true
chmod -R 755 "$MNT_P2"/bin "$MNT_P2"/sbin "$MNT_P2"/usr/bin "$MNT_P2"/usr/sbin "$MNT_P2"/lib "$MNT_P2"/usr/lib "$MNT_P2"/usr/share/udhcpc "$MNT_P2"/www "$MNT_P2"/etc/scripts 2>/dev/null || true
chmod 644 "$MNT_P2"/etc/scripts/10-telnetd "$MNT_P2"/etc/scripts/12-ftpd 2>/dev/null || true
chmod 755 "$MNT_P2"/etc/init.d/rcS "$MNT_P2"/pivot_boot.sh 2>/dev/null || true
chmod 600 "$MNT_P2"/etc/shadow "$MNT_P2"/etc/wpa_supplicant.conf "$MNT_P2"/etc/camera.conf "$MNT_P2"/etc/fang_web.conf "$MNT_P2"/etc/hostapd.conf 2>/dev/null || true

echo "[+] Sincronizando dados com o cartão microSD (isso pode levar alguns segundos)..."
sync

echo "=================================================================="
echo "          [SUCESSO] Cartão microSD preparado com sucesso!         "
echo "=================================================================="
echo "Instruções de Inicialização:"
echo "1. Insira o cartão microSD na Xiaomi XiaoFang e ligue na tomada."
echo "2. Conectividade:"
if [ -n "$WIFI_SSID" ]; then
  echo "   -> A câmera conectará na rede '$WIFI_SSID' via DHCP."
else
  echo "   -> Se já pareada no app: herdará o Wi-Fi da memória interna."
  echo "   -> Se não pareada ou falhar: ativará Hotspot 'XiaoFang-XXXX'"
  echo "      com IP 192.168.4.1 para configuração direta no navegador."
  echo "   -> Para configurar offline no Windows/Mac: crie o arquivo"
  echo "      'wifi.txt' na partição FAT32 do cartão com ssid=... e password=..."
fi
echo "3. O painel estará disponível na porta 80 e o stream RTSP na 554."
echo "=================================================================="
