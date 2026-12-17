#!/bin/sh
export PATH="/bin:/sbin:/usr/bin:/usr/sbin:/media/mmcblk0p2/data/bin:/media/mmcblk0p2/data/sbin:/media/mmcblk0p2/data/usr/bin:/media/mmcblk0p2/data/usr/sbin"

# httpd inherits TZ from rcS at boot, so a timezone saved later would only
# show up after a reboot. Read /etc/TZ on every request instead.
if [ -s /etc/TZ ]; then
  TZ="$(cat /etc/TZ 2>/dev/null)"
  export TZ
fi

# Auto-detect script and config paths with fallback support
if [ -d "/etc/scripts" ]; then
  SCRIPT_DIR="/etc/scripts"
elif [ -d "/media/mmcblk0p2/data/etc/scripts" ]; then
  SCRIPT_DIR="/media/mmcblk0p2/data/etc/scripts"
else
  SCRIPT_DIR="/etc/scripts"
fi

if [ -f "/etc/wpa_supplicant.conf" ]; then
  WPA_CONF="/etc/wpa_supplicant.conf"
elif [ -f "/media/mmcblk0p2/data/etc/wpa_supplicant.conf" ]; then
  WPA_CONF="/media/mmcblk0p2/data/etc/wpa_supplicant.conf"
else
  WPA_CONF="/etc/wpa_supplicant.conf"
fi

if [ -f "/etc/camera.conf" ]; then
  CAMERA_CONF="/etc/camera.conf"
elif [ -f "/media/mmcblk0p2/data/etc/camera.conf" ]; then
  CAMERA_CONF="/media/mmcblk0p2/data/etc/camera.conf"
else
  CAMERA_CONF="/etc/camera.conf"
fi

WEB_AUTH_FILE="/etc/fang_web.conf"
SESSION_DIR="/var/run/fang_sessions"
SESSION_IDLE_TTL=900
mkdir -p "$SESSION_DIR" 2>/dev/null
chmod 700 "$SESSION_DIR" 2>/dev/null

init_auth_config()
{
  if [ ! -f "$WEB_AUTH_FILE" ]; then
    def_salt="9f4c8a21e7b03d52"
    def_hash="$(printf '%s:%s' "$def_salt" "ismart12" | sha3sum | awk '{print $1}')"
    cat << EOF > "$WEB_AUTH_FILE"
WEB_USER="admin"
WEB_SALT="$def_salt"
WEB_HASH="$def_hash"
IS_DEFAULT_PASS="1"
SNAPSHOT_TOKEN=""
EOF
    chmod 600 "$WEB_AUTH_FILE"
  fi
  SNAPSHOT_TOKEN=""
  . "$WEB_AUTH_FILE"
}

write_web_auth_config()
{
  local tmp="${WEB_AUTH_FILE}.tmp.$$"
  umask 077
  cat << EOF > "$tmp"
WEB_USER="${WEB_USER:-admin}"
WEB_SALT="${WEB_SALT}"
WEB_HASH="${WEB_HASH}"
IS_DEFAULT_PASS="${IS_DEFAULT_PASS:-0}"
SNAPSHOT_TOKEN="${SNAPSHOT_TOKEN}"
EOF
  chmod 600 "$tmp"
  mv -f "$tmp" "$WEB_AUTH_FILE"
  sync
}

check_snapshot_token()
{
  init_auth_config
  [ -n "$SNAPSHOT_TOKEN" ] && [ "${#SNAPSHOT_TOKEN}" -ge 16 ] || return 1
  [ -n "$QUERY_STRING" ] || return 1
  local raw_tok=""
  local old_ifs="$IFS"
  IFS='&'
  for pair in $QUERY_STRING; do
    case "$pair" in
      token=*)
        raw_tok="${pair#token=}"
        break
        ;;
    esac
  done
  IFS="$old_ifs"
  [ -n "$raw_tok" ] || return 1
  local clean_tok="$(printf '%s' "$raw_tok" | tr -cd 'a-fA-F0-9')"
  [ "$clean_tok" = "$raw_tok" ] && [ "$clean_tok" = "$SNAPSHOT_TOKEN" ]
}

url_decode()
{
  local encoded="$(printf '%s' "$1" | sed 's/+/ /g')"
  httpd -d "$encoded" 2>/dev/null || printf '%s' "$encoded"
}

html_escape()
{
  printf '%s' "$1" | sed "s/&/\&amp;/g; s/</\&lt;/g; s/>/\&gt;/g; s/\"/\&quot;/g; s/'/\&#39;/g"
}

parse_params()
{
  local raw_query="$QUERY_STRING"
  if [ "$REQUEST_METHOD" = "POST" ] && [ -n "$CONTENT_LENGTH" ] && [ "$CONTENT_LENGTH" -gt 0 ] 2>/dev/null; then
    local post_data="$(dd bs=1 count="$CONTENT_LENGTH" 2>/dev/null)"
    if [ -n "$raw_query" ]; then
      raw_query="${raw_query}&${post_data}"
    else
      raw_query="$post_data"
    fi
  fi

  local old_ifs="$IFS"
  IFS='&'
  for pair in $raw_query; do
    IFS="$old_ifs"
    [ -z "$pair" ] && continue
    local k="${pair%%=*}"
    local v=""
    if [ "$k" != "$pair" ]; then
      v="${pair#*=}"
    fi
    # Allow only alphanumeric and underscore keys
    local clean_k="$(printf '%s' "$k" | sed 's/[^a-zA-Z0-9_]//g')"
    if [ -n "$clean_k" ] && [ "$clean_k" = "$k" ]; then
      local dec_v="$(url_decode "$v")"
      export "F_${clean_k}=${dec_v}"
    fi
  done
  IFS="$old_ifs"
}

get_cookie_sid()
{
  [ -z "$HTTP_COOKIE" ] && return 1
  printf '%s' "$HTTP_COOKIE" | tr ';' '\n' | sed 's/^[[:space:]]*//' | grep '^fang_sid=' | head -n 1 | cut -d'=' -f2 | sed 's/[^a-f0-9]//g'
}

check_session()
{
  AUTH_OK=0
  CSRF_TOKEN=""
  local sid="$(get_cookie_sid)"
  [ -z "$sid" ] && return 1
  local sfile="$SESSION_DIR/sess_$sid"
  [ ! -f "$sfile" ] && return 1

  # Enforce idle timeout (default 15 min) using session file mtime
  local now="$(date +%s)"
  local last_act="$(date -r "$sfile" +%s 2>/dev/null || echo 0)"
  if [ "$last_act" -le 0 ] || [ $((now - last_act)) -gt "$SESSION_IDLE_TTL" ]; then
    rm -f "$sfile" 2>/dev/null
    return 1
  fi

  . "$sfile" 2>/dev/null
  if [ "$SESS_IP" != "$REMOTE_ADDR" ]; then
    return 1
  fi

  # Refresh idle timer on interactive requests (skip for background polling)
  if [ "$1" != "no_touch" ]; then
    touch "$sfile" 2>/dev/null
  fi

  AUTH_OK=1
  CURRENT_SID="$sid"
  CSRF_TOKEN="$SESS_CSRF"
  return 0
}

require_auth()
{
  init_auth_config
  parse_params
  if ! check_session; then
    echo "Content-type: text/html; charset=utf-8"
    echo ""
    cat << 'EOF'
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta http-equiv="refresh" content="0;url=/cgi-bin/login">
<script>window.location.replace("/cgi-bin/login");</script>
</head>
<body style="background:#0f172a;color:#94a3b8;font-family:sans-serif;text-align:center;padding-top:20vh;">
Redirecting to login...
</body>
</html>
EOF
    exit 0
  fi
}

verify_csrf()
{
  if [ -z "$F_csrf" ] || [ "$F_csrf" != "$CSRF_TOKEN" ]; then
    return 1
  fi
  return 0
}

# Camera IPv4 on wlan0 (busybox httpd does not export SERVER_ADDR)
cam_ip()
{
  local ip="$(ifconfig wlan0 2>/dev/null | grep 'inet addr:' | cut -d: -f2 | awk '{print $1}')"
  [ -z "$ip" ] && ip="$SERVER_ADDR"
  printf '%s' "$ip"
}

# "1d 9h 16m" / "9h 16m" from /proc/uptime
uptime_human()
{
  local s="$(cut -d. -f1 /proc/uptime 2>/dev/null)"
  s="${s:-0}"
  local d=$((s / 86400)) h=$((s % 86400 / 3600)) m=$((s % 3600 / 60))
  if [ "$d" -gt 0 ]; then echo "${d}d ${h}h ${m}m"; else echo "${h}h ${m}m"; fi
}

# Human-readable size from KB
kb_human()
{
  awk -v k="${1:-0}" 'BEGIN {
    if (k >= 1048576) printf "%.1f GB", k / 1048576;
    else if (k >= 1024) printf "%.0f MB", k / 1024;
    else printf "%d KB", k }'
}

# "used_kb total_kb percent" for the filesystem holding $1. Busybox df may
# wrap long device names onto their own line, so parse the last line only.
fs_usage()
{
  df -k "$1" 2>/dev/null | awk '{ last = $0 } END {
    n = split(last, a, " ");
    if (n >= 6) { t = a[2]; u = a[3]; p = a[5] } else { t = a[1]; u = a[2]; p = a[4] }
    sub("%", "", p); print u + 0, t + 0, p + 0 }'
}

render_header()
{
  local page_title="$1"
  local active_tab="$2"
  local cam_host="$(cat /etc/hostname 2>/dev/null || echo 'XiaoFang')"
  local cam_ip="$(cam_ip)"

  if [ "$HEADERS_SENT" != "1" ]; then
    echo "Content-type: text/html; charset=utf-8"
    echo "Cache-Control: no-store, no-cache, must-revalidate"
    echo ""
    HEADERS_SENT=1
  fi

  local nav_status="" nav_camera="" nav_motion="" nav_scripts="" nav_network="" nav_system="" nav_security=""
  case "$active_tab" in
    status)   nav_status="active" ;;
    camera)   nav_camera="active" ;;
    motion)   nav_motion="active" ;;
    scripts)  nav_scripts="active" ;;
    network)  nav_network="active" ;;
    system)   nav_system="active" ;;
    security) nav_security="active" ;;
  esac

  cat << EOF
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>${page_title} — ${cam_host}</title>
<style>
:root {
  color-scheme: dark;
  --bg: #0f172a;
  --bg-card: #1e293b;
  --bg-card-alt: #0b1120;
  --border: #334155;
  --text: #f1f5f9;
  --text-muted: #94a3b8;
  --accent: #38bdf8;
  --accent-hover: #0284c7;
  --success: #22c55e;
  --success-bg: rgba(34, 197, 94, 0.15);
  --warn: #f59e0b;
  --warn-bg: rgba(245, 158, 11, 0.15);
  --danger: #ef4444;
  --danger-bg: rgba(239, 68, 68, 0.15);
}
* { box-sizing: border-box; margin: 0; padding: 0; }
body {
  background-color: var(--bg);
  color: var(--text);
  font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Ubuntu, sans-serif;
  line-height: 1.5;
  padding-bottom: 3rem;
}
.topbar {
  background: rgba(15, 23, 42, 0.95);
  border-bottom: 1px solid var(--border);
  position: sticky;
  top: 0;
  z-index: 100;
  backdrop-filter: blur(8px);
}
.topbar-inner {
  max-width: 1180px;
  margin: 0 auto;
  padding: 0.75rem 1.25rem;
  display: flex;
  align-items: center;
  justify-content: space-between;
  flex-wrap: wrap;
  gap: 0.75rem;
}
.brand {
  display: flex;
  align-items: center;
  gap: 0.75rem;
  text-decoration: none;
  color: var(--text);
}
.brand-icon {
  width: 36px;
  height: 36px;
  border-radius: 10px;
  background: linear-gradient(135deg, #0284c7, #38bdf8);
  display: flex;
  align-items: center;
  justify-content: center;
  font-weight: 800;
  font-size: 1.1rem;
  color: #fff;
  box-shadow: 0 2px 10px rgba(56, 189, 248, 0.3);
}
.brand-title { font-weight: 700; font-size: 1.05rem; letter-spacing: -0.01em; }
.brand-sub { font-size: 0.75rem; color: var(--text-muted); font-family: monospace; }
.nav {
  display: flex;
  align-items: center;
  gap: 0.35rem;
  flex-wrap: wrap;
}
.nav a {
  color: var(--text-muted);
  text-decoration: none;
  font-size: 0.875rem;
  font-weight: 500;
  padding: 0.45rem 0.85rem;
  border-radius: 8px;
  transition: all 0.15s ease;
}
.nav a:hover { color: var(--text); background: rgba(255, 255, 255, 0.06); }
.nav a.active {
  color: #fff;
  background: var(--accent-hover);
  box-shadow: 0 2px 8px rgba(2, 132, 199, 0.35);
}
.nav a.logout {
  color: #fca5a5;
  border: 1px solid rgba(239, 68, 68, 0.3);
  margin-left: 0.35rem;
}
.nav a.logout:hover { background: var(--danger-bg); color: #fff; }
.container {
  max-width: 1180px;
  margin: 1.5rem auto;
  padding: 0 1.25rem;
}
.grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(min(250px, 100%), 1fr));
  gap: 1rem;
  margin-bottom: 1.25rem;
}
.grid-2 {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(min(360px, 100%), 1fr));
  gap: 1.25rem;
  margin-bottom: 1.25rem;
}
.card {
  background: var(--bg-card);
  border: 1px solid var(--border);
  border-radius: 12px;
  padding: 1.25rem;
  margin-bottom: 1.25rem;
  box-shadow: 0 4px 16px rgba(0, 0, 0, 0.2);
}
.card-header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  flex-wrap: wrap;
  gap: 0.6rem;
  margin-bottom: 1rem;
  padding-bottom: 0.75rem;
  border-bottom: 1px solid var(--border);
}
.card-title {
  font-size: 1rem;
  font-weight: 600;
  color: var(--text);
  display: flex;
  align-items: center;
  gap: 0.5rem;
}
.kpi-label { font-size: 0.78rem; text-transform: uppercase; letter-spacing: 0.04em; color: var(--text-muted); margin-bottom: 0.35rem; }
.kpi-val { font-size: 1.35rem; font-weight: 700; color: var(--text); margin-bottom: 0.35rem; }
.kpi-sub { font-size: 0.8rem; color: var(--text-muted); }
.badge {
  display: inline-flex;
  align-items: center;
  padding: 0.2rem 0.6rem;
  border-radius: 999px;
  font-size: 0.75rem;
  font-weight: 600;
  white-space: nowrap;
}
.badge-success { background: var(--success-bg); color: #4ade80; border: 1px solid rgba(34, 197, 94, 0.3); }
.badge-warn { background: var(--warn-bg); color: #fbbf24; border: 1px solid rgba(245, 158, 11, 0.3); }
.badge-danger { background: var(--danger-bg); color: #f87171; border: 1px solid rgba(239, 68, 68, 0.3); }
.badge-muted { background: rgba(148, 163, 184, 0.15); color: #cbd5e1; border: 1px solid rgba(148, 163, 184, 0.25); }
.alert {
  padding: 0.9rem 1.1rem;
  border-radius: 10px;
  margin-bottom: 1.25rem;
  font-size: 0.875rem;
  display: flex;
  align-items: center;
  justify-content: space-between;
  gap: 1rem;
  flex-wrap: wrap;
}
.alert-warn { background: var(--warn-bg); border: 1px solid rgba(245, 158, 11, 0.4); color: #fde68a; }
.alert-success { background: var(--success-bg); border: 1px solid rgba(34, 197, 94, 0.4); color: #bbf7d0; }
.alert-danger { background: var(--danger-bg); border: 1px solid rgba(239, 68, 68, 0.4); color: #fecaca; }
.form-group { margin-bottom: 1rem; }
.form-row {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(min(200px, 100%), 1fr));
  gap: 1rem;
  margin-bottom: 1rem;
}
label {
  display: block;
  font-size: 0.82rem;
  font-weight: 500;
  color: #cbd5e1;
  margin-bottom: 0.35rem;
}
input[type="text"], input[type="password"], input[type="number"], select {
  width: 100%;
  background: var(--bg-card-alt);
  border: 1px solid var(--border);
  color: var(--text);
  padding: 0.55rem 0.75rem;
  border-radius: 8px;
  font-size: 0.875rem;
  outline: none;
  transition: border-color 0.15s;
}
input:focus, select:focus { border-color: var(--accent); }
input[type="range"] { width: 100%; accent-color: var(--accent); }
.btn {
  display: inline-flex;
  align-items: center;
  justify-content: center;
  gap: 0.4rem;
  padding: 0.5rem 0.95rem;
  border-radius: 8px;
  font-size: 0.84rem;
  font-weight: 600;
  border: 1px solid transparent;
  cursor: pointer;
  text-decoration: none;
  transition: all 0.15s;
  background: var(--accent-hover);
  color: #fff;
}
.btn:hover { background: #0369a1; }
.btn-sm { padding: 0.32rem 0.65rem; font-size: 0.78rem; border-radius: 6px; }
.btn-secondary { background: #334155; color: var(--text); border-color: #475569; }
.btn-secondary:hover { background: #475569; }
.btn-success { background: #16a34a; color: #fff; }
.btn-success:hover { background: #15803d; }
.btn-danger { background: rgba(239, 68, 68, 0.2); color: #fca5a5; border-color: rgba(239, 68, 68, 0.4); }
.btn-danger:hover { background: #dc2626; color: #fff; }
.btn:disabled { opacity: 0.45; cursor: not-allowed; }
.tbl-wrap { overflow-x: auto; }
table.tbl {
  width: 100%;
  border-collapse: collapse;
  font-size: 0.85rem;
}
table.tbl th, table.tbl td {
  padding: 0.65rem 0.8rem;
  text-align: left;
  border-bottom: 1px solid var(--border);
}
table.tbl th {
  color: var(--text-muted);
  font-weight: 600;
  font-size: 0.76rem;
  text-transform: uppercase;
  letter-spacing: 0.04em;
  background: rgba(15, 23, 42, 0.4);
}
table.tbl tr:hover td { background: rgba(255, 255, 255, 0.02); }
pre.codebox {
  background: var(--bg-card-alt);
  border: 1px solid var(--border);
  border-radius: 8px;
  padding: 0.85rem;
  font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  font-size: 0.78rem;
  color: #cbd5e1;
  overflow: auto;
  max-width: 100%;
  max-height: 360px;
  line-height: 1.45;
}
.progress {
  width: 100%;
  height: 8px;
  background: var(--bg-card-alt);
  border-radius: 999px;
  overflow: hidden;
  margin: 0.4rem 0;
}
.progress-bar {
  height: 100%;
  background: linear-gradient(90deg, #0284c7, #38bdf8);
  border-radius: 999px;
}
.code-inline {
  background: var(--bg-card-alt);
  border: 1px solid var(--border);
  padding: 0.25rem 0.55rem;
  border-radius: 6px;
  font-family: monospace;
  font-size: 0.82rem;
  color: #38bdf8;
}
/* Grid children may shrink below their content (long <pre>, URLs) */
.grid > *, .grid-2 > *, .form-row > *, .dash-top > * { min-width: 0; }
/* Dark native scrollbars */
* { scrollbar-color: #334155 transparent; scrollbar-width: thin; }
::-webkit-scrollbar { width: 10px; height: 10px; }
::-webkit-scrollbar-track { background: transparent; }
::-webkit-scrollbar-thumb { background: #334155; border-radius: 8px; border: 2px solid var(--bg-card-alt); }
.nowrap { white-space: nowrap; }
pre.codebox.wrap { white-space: pre-wrap; overflow-wrap: anywhere; }
.btn-row { display: flex; gap: 0.5rem; flex-wrap: wrap; align-items: center; }
.header-actions { display: flex; gap: 0.5rem; align-items: center; flex-wrap: wrap; }
.cell-sub { font-size: 0.74rem; color: var(--text-muted); margin-top: 0.3rem; }
.hint { font-size: 0.78rem; color: var(--text-muted); }
details > summary { cursor: pointer; color: var(--text); font-weight: 600; font-size: 0.95rem; list-style-position: inside; }
details[open] > summary { margin-bottom: 0.85rem; }
/* Dashboard: live view beside a stack of compact KPI cards */
.dash-top { display: grid; grid-template-columns: minmax(0, 1.65fr) minmax(0, 1fr); gap: 1rem; margin-bottom: 1.25rem; align-items: start; }
.kpi-stack { display: grid; gap: 0.75rem; align-content: start; }
.kpi-stack .card { margin-bottom: 0; padding: 0.9rem 1.1rem; }
.kpi-head { display: flex; align-items: center; justify-content: space-between; gap: 0.5rem; margin-bottom: 0.2rem; }
.kpi-head .kpi-label { margin-bottom: 0; }
.kpi-stack .kpi-val { font-size: 1.15rem; margin-bottom: 0.15rem; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.preview-frame { background: #0b1329; border-radius: 8px; aspect-ratio: 16 / 9; display: flex; align-items: center; justify-content: center; overflow: hidden; margin-bottom: 0.85rem; }
.preview-frame img { width: 100%; height: 100%; object-fit: contain; display: block; cursor: pointer; }
.preview-frame.wide { max-width: 760px; margin-left: auto; margin-right: auto; }
.url-row { display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap; gap: 0.6rem; }
.url-row .code-inline { overflow-wrap: anywhere; }
.kv { width: 100%; border-collapse: collapse; font-size: 0.85rem; }
.kv td { padding: 0.45rem 0; border-bottom: 1px solid var(--border); }
.kv td:last-child { text-align: right; color: var(--text-muted); font-family: ui-monospace, monospace; font-size: 0.8rem; }
.meter-row { margin-bottom: 0.9rem; }
.meter-row .meter-head { display: flex; justify-content: space-between; font-size: 0.82rem; color: #cbd5e1; }
/* Sticky "unsaved changes" bar */
.sticky-bar { position: fixed; left: 0; right: 0; bottom: 0; z-index: 200; display: none; background: rgba(15, 23, 42, 0.97); border-top: 1px solid var(--accent-hover); box-shadow: 0 -6px 20px rgba(0, 0, 0, 0.45); backdrop-filter: blur(8px); }
.sticky-bar.show { display: block; }
.sticky-inner { max-width: 1180px; margin: 0 auto; padding: 0.7rem 1.25rem; display: flex; align-items: center; justify-content: space-between; gap: 0.75rem; flex-wrap: wrap; font-size: 0.875rem; color: #fde68a; }
body.has-sticky { padding-bottom: 5rem; }
@media (max-width: 860px) {
  .dash-top { grid-template-columns: 1fr; }
}
@media (max-width: 720px) {
  .topbar-inner { padding: 0.6rem 0.9rem; }
  .nav { width: 100%; flex-wrap: nowrap; overflow-x: auto; scrollbar-width: none; }
  .nav::-webkit-scrollbar { display: none; }
  .nav a { white-space: nowrap; }
  .container { padding: 0 0.8rem; margin-top: 1rem; }
  .card { padding: 1rem; }
  .alert { padding: 0.8rem 0.9rem; }
  /* Tables marked .tbl-stack become one card per row */
  table.tbl-stack thead { display: none; }
  table.tbl-stack, table.tbl-stack tbody, table.tbl-stack tr, table.tbl-stack td { display: block; width: 100%; }
  table.tbl-stack tr { border: 1px solid var(--border); border-radius: 10px; padding: 0.55rem 0.8rem; margin-bottom: 0.75rem; background: var(--bg-card-alt); }
  table.tbl-stack tr:hover td { background: transparent; }
  table.tbl-stack td { border: none; padding: 0.3rem 0; display: flex; justify-content: space-between; align-items: flex-start; gap: 0.75rem; text-align: right !important; }
  table.tbl-stack td::before { content: attr(data-label); color: var(--text-muted); font-size: 0.7rem; text-transform: uppercase; letter-spacing: 0.04em; text-align: left; flex-shrink: 0; padding-top: 0.15rem; }
  table.tbl-stack td.td-name { font-size: 0.95rem; }
  table.tbl-stack td.td-name::before, table.tbl-stack td.td-desc::before, table.tbl-stack td.td-actions::before { display: none; }
  table.tbl-stack td.td-desc { display: block; text-align: left !important; padding-top: 0; }
  table.tbl-stack td.td-actions { justify-content: flex-start; flex-wrap: wrap; white-space: normal !important; padding-top: 0.55rem; }
  table.tbl-stack td.td-actions form, table.tbl-stack td.td-actions a { margin-left: 0 !important; }
}
</style>
</head>
<body>
<header class="topbar">
  <div class="topbar-inner">
    <a href="/cgi-bin/status" class="brand">
      <div class="brand-icon">XF</div>
      <div>
        <div class="brand-title">${cam_host}</div>
        <div class="brand-sub">${cam_ip} &bull; XiaoFang Secure OS</div>
      </div>
    </a>
    <nav class="nav">
      <a href="/cgi-bin/status" class="${nav_status}">Dashboard</a>
      <a href="/cgi-bin/camera" class="${nav_camera}">Camera &amp; RTSP</a>
      <a href="/cgi-bin/motion" class="${nav_motion}">Motion</a>
      <a href="/cgi-bin/scripts" class="${nav_scripts}">Services</a>
      <a href="/cgi-bin/network" class="${nav_network}">Wi-Fi Network</a>
      <a href="/cgi-bin/system" class="${nav_system}">System</a>
      <a href="/cgi-bin/security" class="${nav_security}">Security</a>
      <a href="/cgi-bin/login?cmd=logout" class="logout">Logout</a>
    </nav>
  </div>
</header>
<main class="container">
EOF

  if [ "$IS_DEFAULT_PASS" = "1" ] && [ "$active_tab" != "security" ]; then
    cat << 'EOF'
<div class="alert alert-warn">
  <div><strong>Security Notice:</strong> The camera is currently using the default password (<code>ismart12</code>). Change your password now to secure the web console and SSH.</div>
  <a href="/cgi-bin/security" class="btn btn-sm">Change Password Now</a>
</div>
EOF
  fi
}

render_footer()
{
  cat << 'EOF'
</main>
<script>
function copyText(text, btn) {
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(text);
  } else {
    var t = document.createElement("textarea");
    t.value = text;
    document.body.appendChild(t);
    t.select();
    document.execCommand("copy");
    document.body.removeChild(t);
  }
  if (btn) {
    var orig = btn.innerText;
    btn.innerText = "Copied!";
    setTimeout(function(){ btn.innerText = orig; }, 1800);
  }
}
function togglePwd(id) {
  var el = document.getElementById(id);
  if (el) el.type = (el.type === "password") ? "text" : "password";
}
function refreshSnapshot(btn) {
  var img = document.getElementById("preview-img");
  if (!img) return;
  if (btn) { btn.disabled = true; btn.dataset.label = btn.innerText; btn.innerText = "Capturing..."; }
  var done = function() { if (btn) { btn.disabled = false; btn.innerText = btn.dataset.label; } };
  img.onload = done;
  img.onerror = done;
  img.src = "/cgi-bin/snapshot.cgi?t=" + new Date().getTime();
}
// Log boxes (pre.tail) open scrolled to the newest entry
(function() {
  var boxes = document.querySelectorAll("pre.tail");
  for (var i = 0; i < boxes.length; i++) boxes[i].scrollTop = boxes[i].scrollHeight;
})();
</script>
</body>
</html>
EOF
}
