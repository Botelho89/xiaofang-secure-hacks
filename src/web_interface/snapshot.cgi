#!/bin/sh
# ==============================================================================
# snapshot.cgi - Endpoint HTTP de Captura/Entrega de Snapshot da Câmera XiaoFang
# ==============================================================================
PREVIEW_FILE="/tmp/preview.jpg"

if [ -f "$PREVIEW_FILE" ]; then
  echo "Content-Type: image/jpeg"
  echo "Cache-Control: no-cache, no-store, must-revalidate"
  echo "Pragma: no-cache"
  echo "Expires: 0"
  echo ""
  cat "$PREVIEW_FILE"
else
  # Se ainda não houver snapshot salvo em /tmp, entrega um SVG leve e explicativo
  echo "Content-Type: image/svg+xml"
  echo "Cache-Control: no-cache, no-store, must-revalidate"
  echo ""
  cat << 'EOF'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 640 360" width="100%" height="100%">
  <rect width="640" height="360" fill="#0b1329"/>
  <rect x="20" y="20" width="600" height="320" rx="14" fill="#1e293b" stroke="#334155" stroke-width="2"/>
  <circle cx="320" cy="140" r="48" fill="#0284c7" opacity="0.15"/>
  <circle cx="320" cy="140" r="32" fill="none" stroke="#38bdf8" stroke-width="3"/>
  <circle cx="320" cy="140" r="14" fill="#38bdf8"/>
  <path d="M260 115 L285 95 L355 95 L380 115 Z" fill="#334155"/>
  <rect x="250" y="110" width="140" height="85" rx="12" fill="none" stroke="#38bdf8" stroke-width="2.5"/>
  <text x="320" y="230" fill="#f8fafc" font-family="system-ui, -apple-system, sans-serif" font-size="16" font-weight="700" text-anchor="middle">Stream RTSP Full HD 1080p Ativo</text>
  <text x="320" y="258" fill="#38bdf8" font-family="monospace" font-size="13" text-anchor="middle">rtsp://admin:ismart12@192.168.0.201/unicast</text>
  <text x="320" y="288" fill="#94a3b8" font-family="system-ui, -apple-system, sans-serif" font-size="12" text-anchor="middle">Abra no VLC, Home Assistant ou Frigate para monitoramento em tempo real.</text>
</svg>
EOF
fi
