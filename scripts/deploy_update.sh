#!/usr/bin/env bash
# ==============================================================================
# deploy_update.sh - Deploy and apply a xiaofang-os-*.tar.gz release over SSH
# ==============================================================================
set -euo pipefail

PKG="${1:-}"
CAM_IP="${2:-${CAM_IP:-192.168.10.110}}"
CAM_USER="${CAM_USER:-root}"
CAM_PASS="${CAM_PASS:-ismart12}"

if [ -z "$PKG" ] || [ ! -f "$PKG" ]; then
    echo "Usage: $0 <build/releases/xiaofang-os-*.tar.gz> [camera_ip]" >&2
    exit 1
fi

SSH_OPTS=(
    -o StrictHostKeyChecking=no
    -o UserKnownHostsFile=/dev/null
    -o LogLevel=ERROR
    -o HostKeyAlgorithms=+ssh-rsa
    -o PubkeyAcceptedAlgorithms=+ssh-rsa
    -o ConnectTimeout=8
)

run_ssh() {
    if command -v sshpass >/dev/null 2>&1; then
        sshpass -p "$CAM_PASS" ssh "${SSH_OPTS[@]}" "${CAM_USER}@${CAM_IP}" "$@"
    else
        ssh "${SSH_OPTS[@]}" "${CAM_USER}@${CAM_IP}" "$@"
    fi
}

echo "[+] Uploading $(basename "$PKG") to ${CAM_USER}@${CAM_IP}:/var/updates/incoming.tar.gz..."
run_ssh "mkdir -p /var/updates && cat > /var/updates/incoming.tar.gz" < "$PKG"

echo "[+] Verifying package on camera..."
run_ssh "/usr/bin/fang-update verify /var/updates/incoming.tar.gz"

echo "[+] Applying update on camera..."
run_ssh "/usr/bin/fang-update apply /var/updates/incoming.tar.gz && rm -f /var/updates/incoming.tar.gz"

echo "[+] Current update status:"
run_ssh "/usr/bin/fang-update status"
