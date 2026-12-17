#!/bin/sh
# ==============================================================================
# snapshot.cgi - On-Demand Camera Snapshot Capture and Delivery
# Integrates with RTSP server via hardware MJPEG (/dev/video2)
# WITHOUT INTERRUPTING OR DROPPING ACTIVE RTSP STREAMING CLIENTS
# ==============================================================================
. ./func.cgi
if ! check_session no_touch && ! check_snapshot_token; then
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

# BUG-012: each hardware capture briefly freezes the RTSP video and uploads
# ~105 KB over Wi-Fi, so take at most one new picture every 5 seconds and serve
# the current one in between. The RTSP server enforces the same 5 s minimum.
MAX_AGE=5
SHOULD_CAPTURE=1
if [ -f "$PREVIEW_FILE" ]; then
  # BusyBox 1.22 on the camera has no "stat" applet; "date -r" reads the mtime.
  FILE_TIME=$(date -r "$PREVIEW_FILE" +%s 2>/dev/null || echo 0)
  AGE=$((NOW - FILE_TIME))
  if [ "$AGE" -ge 0 ] && [ "$AGE" -lt "$MAX_AGE" ]; then
    SHOULD_CAPTURE=0
  fi
fi

# A lock left behind by a killed request must not block captures forever.
if [ -d "$LOCK_FILE" ]; then
  LOCK_TIME=$(date -r "$LOCK_FILE" +%s 2>/dev/null || echo 0)
  [ $((NOW - LOCK_TIME)) -gt 10 ] && rmdir "$LOCK_FILE" 2>/dev/null
fi

# Wait (up to 1.5 s) for the RTSP server to finish the capture it is doing:
# a capture takes ~0.65 s.
wait_for_capture() {
  i=0
  while [ -f "$REQ_FILE" ] && [ "$i" -lt 30 ]; do
    usleep 50000
    i=$((i + 1))
  done
}

if [ "$SHOULD_CAPTURE" = "1" ]; then
  if mkdir "$LOCK_FILE" 2>/dev/null; then
    # Signal running RTSP server for snapshot via file trigger and USR1 signal
    touch "$REQ_FILE"
    killall -USR1 snx_rtsp_server_auth snx_rtsp_server 2>/dev/null
    wait_for_capture
    rmdir "$LOCK_FILE" 2>/dev/null
  else
    # Another request is already capturing: wait for it and share its picture.
    wait_for_capture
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
