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

# 2.1 Configuração Inteligente de Wi-Fi (FAT32 -> Herança de Fábrica -> Auto-AP)
if [ -f "/media/mmcblk0p1/wifi.txt" ]; then
    w_ssid="$(grep -i '^ssid=' /media/mmcblk0p1/wifi.txt 2>/dev/null | head -n 1 | cut -d= -f2- | tr -d '\r\n"')"
    w_pass="$(grep -iE '^(psk|password|pass)=' /media/mmcblk0p1/wifi.txt 2>/dev/null | head -n 1 | cut -d= -f2- | tr -d '\r\n"')"
    if [ -n "$w_ssid" ]; then
        echo "[+] Configurando Wi-Fi a partir de /media/mmcblk0p1/wifi.txt (SSID: $w_ssid)..." >> "$LOG_FILE"
        if [ -n "$w_pass" ]; then
            cat << EOF > "$NEW_ROOT/etc/wpa_supplicant.conf"
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1

network={
	ssid="${w_ssid}"
	key_mgmt=WPA-PSK
	pairwise=CCMP TKIP
	group=CCMP TKIP WEP104 WEP40
	psk="${w_pass}"
	scan_ssid=1
	priority=2
}
EOF
        else
            cat << EOF > "$NEW_ROOT/etc/wpa_supplicant.conf"
ctrl_interface=/var/run/wpa_supplicant
ctrl_interface_group=0
ap_scan=1

network={
	ssid="${w_ssid}"
	key_mgmt=NONE
}
EOF
        fi
        chmod 600 "$NEW_ROOT/etc/wpa_supplicant.conf"
    fi
elif [ -f "/media/mmcblk0p1/wpa_supplicant.conf" ] && ! grep -q "SUA_REDE_WIFI" "/media/mmcblk0p1/wpa_supplicant.conf" 2>/dev/null; then
    echo "[+] Aplicando configuracao Wi-Fi da particao FAT32 (wpa_supplicant.conf)..." >> "$LOG_FILE"
    cp -a /media/mmcblk0p1/wpa_supplicant.conf "$NEW_ROOT/etc/wpa_supplicant.conf"
    chmod 600 "$NEW_ROOT/etc/wpa_supplicant.conf"
elif [ -f "/etc/wpa_supplicant.conf" ]; then
    if [ ! -f "$NEW_ROOT/etc/wpa_supplicant.conf" ] || grep -q "SUA_REDE_WIFI" "$NEW_ROOT/etc/wpa_supplicant.conf" 2>/dev/null; then
        echo "[+] Herdando configuracao de Wi-Fi ativa da camera..." >> "$LOG_FILE"
        cp -a /etc/wpa_supplicant.conf "$NEW_ROOT/etc/wpa_supplicant.conf"
        chmod 600 "$NEW_ROOT/etc/wpa_supplicant.conf"
    fi
fi

# 3. Transfere a execução para o script mestre do novo SO dentro do chroot
echo "[+] Disparando /etc/init.d/rcS dentro do novo ambiente chroot..." >> "$LOG_FILE"
echo "==========================================================" >> "$LOG_FILE"

# Dispara a inicialização do novo sistema gravando o log na partição FAT32 do SD
chroot "$NEW_ROOT" /bin/sh /etc/init.d/rcS >> "$LOG_FILE" 2>&1 &

echo "[+] XiaoFang Secure OS disparado com sucesso em segundo plano!" >> "$LOG_FILE"
