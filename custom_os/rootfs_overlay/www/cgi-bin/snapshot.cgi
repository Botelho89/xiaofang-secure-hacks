#!/bin/sh
# ==============================================================================
# snapshot.cgi - On-Demand Camera Snapshot Capture and Delivery
# Integrates with RTSP server via hardware MJPEG (/dev/video2)
# WITHOUT INTERRUPTING OR DROPPING ACTIVE RTSP STREAMING CLIENTS
# ==============================================================================
. ./func.cgi
if ! check_session; then
  echo "Status: 401 Unauthorized"
  echo "Content-Type: text/plain"
  echo "Cache-Control: no-store"
  echo ""
  echo "Authentication required."
  exit 0
fi

PREVIEW_FILE="/tmp/preview.jpg"
REQ_FILE="/tmp/snapshot_req"
LOCK_FILE="/tmp/snapshot.lock"
NOW=$(date +%s)

# 1-second rate limiting to reuse fresh preview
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
    # Signal running RTSP server for snapshot via file trigger and USR1 signal
    touch "$REQ_FILE"
    killall -USR1 snx_rtsp_server_auth snx_rtsp_server 2>/dev/null

    # Wait for RTSP server to complete snapshot write (up to 400ms)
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
  echo "Failed to generate camera preview."
fi
