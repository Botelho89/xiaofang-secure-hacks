#!/bin/sh
# ==============================================================================
# snapshot.cgi - Captura e Entrega Sob Demanda de Snapshot Real da Câmera
# Utiliza o codificador JPEG de hardware da Sonix (/usr/bin/snx_snapshot)
# ==============================================================================
PREVIEW_FILE="/tmp/preview.jpg"
LOCK_FILE="/tmp/snapshot.lock"
NOW=$(date +%s)

# Rate limiting de 2 segundos para proteger o hardware de spam de cliques
SHOULD_CAPTURE=1
if [ -f "$PREVIEW_FILE" ]; then
  FILE_TIME=$(stat -c %Y "$PREVIEW_FILE" 2>/dev/null || echo 0)
  AGE=$((NOW - FILE_TIME))
  if [ "$AGE" -lt 2 ]; then
    SHOULD_CAPTURE=0
  fi
fi

if [ "$SHOULD_CAPTURE" = "1" ] && [ -x "/usr/bin/snx_snapshot" ]; then
  # Evita execuções concorrentes com lock atômico
  if mkdir "$LOCK_FILE" 2>/dev/null; then
    # Pausa brevemente o RTSP server para liberar o ISP da Sonix
    killall snx_rtsp_server_auth 2>/dev/null
    usleep 250000

    # Captura 1 frame direto pelo hardware JPEG encoder (1280x720 HD)
    LD_LIBRARY_PATH=/usr/lib /usr/bin/snx_snapshot "$PREVIEW_FILE" 1280 720 >/dev/null 2>&1

    # Relança o RTSP server em segundo plano imediatamente
    if [ -x "/etc/scripts/20-rtsp-server" ]; then
      /etc/scripts/20-rtsp-server start >/dev/null 2>&1 &
    fi

    rmdir "$LOCK_FILE" 2>/dev/null
  fi
fi

if [ -f "$PREVIEW_FILE" ]; then
  echo "Content-Type: image/jpeg"
  echo "Cache-Control: no-cache, no-store, must-revalidate"
  echo "Pragma: no-cache"
  echo "Expires: 0"
  echo ""
  cat "$PREVIEW_FILE"
else
  echo "Content-Type: text/plain"
  echo "Status: 503 Service Unavailable"
  echo ""
  echo "Falha ao gerar preview da camera."
fi
