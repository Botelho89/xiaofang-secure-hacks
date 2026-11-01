#!/bin/sh
# ==============================================================================
# XiaoFang Secure OS - Script de Transição de Raiz (pivot / chroot)
# ==============================================================================

NEW_ROOT="/media/mmcblk0p2"
LOG_FILE="/media/mmcblk0p1/custom_boot.log"

echo "==========================================================" > "$LOG_FILE"
echo " [XiaoFang Secure OS] Iniciando transicao para o Novo SO..." >> "$LOG_FILE"
echo " Data: $(date)" >> "$LOG_FILE"
echo "==========================================================" >> "$LOG_FILE"

# 1. Verifica se a raiz do novo SO está presente no SD
if [ ! -d "$NEW_ROOT/bin" ] || [ ! -f "$NEW_ROOT/etc/init.d/rcS" ]; then
    echo "[-] ERRO: Novo sistema operacional nao detectado em $NEW_ROOT!" >> "$LOG_FILE"
    echo "    Abortando boot customizado e mantendo sistema stock." >> "$LOG_FILE"
    exit 1
fi

# 2. Prepara os pseudo-sistemas de arquivos essenciais
echo "[+] Vinculando /proc, /sys, /dev e /dev/pts no novo rootfs..." >> "$LOG_FILE"
mkdir -p "$NEW_ROOT/proc" "$NEW_ROOT/sys" "$NEW_ROOT/dev" "$NEW_ROOT/tmp" "$NEW_ROOT/rom" "$NEW_ROOT/usr/share/udhcpc"

mount -t proc none "$NEW_ROOT/proc" 2>/dev/null
mount -t sysfs none "$NEW_ROOT/sys" 2>/dev/null
mount --bind /dev "$NEW_ROOT/dev" 2>/dev/null
mount -t devpts devpts "$NEW_ROOT/dev/pts" 2>/dev/null

# 2.1 Herança automática de Wi-Fi: se o SD tiver o template padrão, herda as credenciais ativas da câmera
if [ -f "/etc/wpa_supplicant.conf" ]; then
    if [ ! -f "$NEW_ROOT/etc/wpa_supplicant.conf" ] || grep -q "SUA_REDE_WIFI" "$NEW_ROOT/etc/wpa_supplicant.conf" 2>/dev/null; then
        echo "[+] Herdando configuracao de Wi-Fi ativa da camera..." >> "$LOG_FILE"
        cp -a /etc/wpa_supplicant.conf "$NEW_ROOT/etc/wpa_supplicant.conf"
    fi
fi

# 3. Transfere a execução para o script mestre do novo SO dentro do chroot
echo "[+] Disparando /etc/init.d/rcS dentro do novo ambiente chroot..." >> "$LOG_FILE"
echo "==========================================================" >> "$LOG_FILE"

# Dispara a inicialização do novo sistema gravando o log na partição FAT32 do SD
chroot "$NEW_ROOT" /bin/sh /etc/init.d/rcS >> "$LOG_FILE" 2>&1 &

echo "[+] XiaoFang Secure OS disparado com sucesso em segundo plano!" >> "$LOG_FILE"
