#!/bin/sh
# ==============================================================================
# snapshot.cgi - Captura e Entrega Sob Demanda de Snapshot Real da Câmera
# Utiliza disparo integrado no servidor RTSP via hardware MJPEG (/dev/video2)
# SEM NUNCA INTERROMPER OU DERRUBAR CONEXÕES ATIVAS DE STREAMING RTSP
# ==============================================================================
PREVIEW_FILE="/tmp/preview.jpg"
REQ_FILE="/tmp/snapshot_req"
LOCK_FILE="/tmp/snapshot.lock"
NOW=$(date +%s)

# Rate limiting de 1 segundo para reutilizar preview recente
SHOULD_CAPTURE=1
if [ -f "$PREVIEW_FILE" ]; then
  FILE_TIME=$(stat -c %Y "$PREVIEW_FILE" 2>/dev/null || echo 0)
  AGE=$((NOW - FILE_TIME))
  if [ "$AGE" -lt 1 ]; then
    SHOULD_CAPTURE=0
  fi
fi

if [ "$SHOULD_CAPTURE" = "1" ]; then
  if mkdir "$LOCK_FILE" 2>/dev/null; then
    # Solicita snapshot ao RTSP server em execução via trigger e sinal USR1
    touch "$REQ_FILE"
    killall -USR1 snx_rtsp_server_auth snx_rtsp_server 2>/dev/null

    # Aguarda o RTSP server processar a captura (até 400ms)
    i=0
    while [ -f "$REQ_FILE" ] && [ "$i" -lt 8 ]; do
      usleep 50000
      i=$((i + 1))
    done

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
