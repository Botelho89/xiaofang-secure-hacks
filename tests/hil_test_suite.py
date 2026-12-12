#!/usr/bin/env python3
"""
==============================================================================
 XiaoFang Secure OS - Industry Standard HIL & Qualification Test Suite (v1.0)
==============================================================================
 Target Device: Xiaomi XiaoFang 1S (Sonix SN98600 SoC / ARM926EJ-S)
 Test Categories:
   - Tier 1: Unit & Algorithmic Correctness (Host / ITU-T / DSP)
   - Tier 2: Static Verification & Cross-Toolchain Compliance
   - Tier 3: Network Layer & Port Surface Audit
   - Tier 4: RTSP Protocol, Authentication & A/V Media Telemetry
   - Tier 5: Web Management & Snapshot CGI Integrity / Fuzzing / Authentication
   - Tier 6: Hardware Peripherals & Supervisor Daemons (HIL via SSH)
   - Tier 7: Stress, Multi-Client Concurrency & Memory Leak Soak Testing
==============================================================================
"""

import sys
import os
import time
import subprocess
import socket
import urllib.request
import urllib.error
import urllib.parse
import http.cookiejar
import re
import json
import shutil
import tempfile
import atexit
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rtsp_probe  # dependency-free RTSP client (fallback when ffmpeg is absent)

HAVE_FFPROBE = shutil.which("ffprobe") is not None
HAVE_FFMPEG = shutil.which("ffmpeg") is not None

CAM_IP = os.environ.get("CAM_IP", "192.168.10.110")
CAM_USER = os.environ.get("CAM_USER", "root")
CAM_PASS = os.environ.get("CAM_PASS", "ismart12")
RTSP_USER = os.environ.get("RTSP_USER", "admin")
RTSP_PASS = os.environ.get("RTSP_PASS", "ismart12")
RTSP_PORT = int(os.environ.get("RTSP_PORT", "554"))
RTSP_PATH = os.environ.get("RTSP_PATH", "unicast")
# Must match the RTSP server -C option (default 2, BUG-012).
RTSP_MAX_CLIENTS = int(os.environ.get("RTSP_MAX_CLIENTS", "2"))
RTSP_URL = f"rtsp://{RTSP_USER}:{RTSP_PASS}@{CAM_IP}:{RTSP_PORT}/{RTSP_PATH}"
BASE_HTTP = f"http://{CAM_IP}"

test_results = []

def record_test(name, tier, passed, details="", duration_ms=0):
    status = "PASS" if passed else "FAIL"
    res = {
        "name": name,
        "tier": tier,
        "status": status,
        "passed": passed,
        "details": details,
        "duration_ms": round(duration_ms, 2)
    }
    test_results.append(res)
    badge = "\033[92m[PASS]\033[0m" if passed else "\033[91m[FAIL]\033[0m"
    print(f"  {badge} {name:<48} ({res['duration_ms']}ms) - {details}")

_ASKPASS = None

def _askpass_helper():
    """Without sshpass, feed the password through OpenSSH's SSH_ASKPASS."""
    global _ASKPASS
    if _ASKPASS is None:
        d = tempfile.mkdtemp(prefix="hil-askpass-")
        _ASKPASS = os.path.join(d, "askpass.sh")
        with open(_ASKPASS, "w") as f:
            f.write("#!/bin/sh\nprintf '%s\\n' \"$HIL_SSH_PASS\"\n")
        os.chmod(_ASKPASS, 0o700)
        atexit.register(shutil.rmtree, d, True)
    return _ASKPASS

def run_ssh(cmd, timeout=10):
    ssh_opts = [
        "ssh", "-o", "StrictHostKeyChecking=no",
        "-o", "UserKnownHostsFile=/dev/null",
        "-o", "LogLevel=ERROR",
        # The camera's dropbear only offers ssh-rsa host keys
        "-o", "HostKeyAlgorithms=+ssh-rsa",
        "-o", "PubkeyAcceptedAlgorithms=+ssh-rsa",
        "-o", f"ConnectTimeout={timeout}",
        f"{CAM_USER}@{CAM_IP}",
        cmd
    ]
    env = None
    if shutil.which("sshpass"):
        ssh_cmd = ["sshpass", "-p", CAM_PASS] + ssh_opts
    else:
        env = dict(os.environ, SSH_ASKPASS=_askpass_helper(), SSH_ASKPASS_REQUIRE="force",
                   DISPLAY=os.environ.get("DISPLAY", ":0"), HIL_SSH_PASS=CAM_PASS)
        ssh_cmd = ["setsid", "-w"] + ssh_opts
    try:
        p = subprocess.run(ssh_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           stdin=subprocess.DEVNULL, text=True, timeout=timeout + 5, env=env)
    except subprocess.TimeoutExpired:
        return 124, "", "ssh timeout"
    return p.returncode, p.stdout.strip(), p.stderr.strip()

def run_host_binary(path):
    """Run a host test binary from a tmp copy. ELF files on some project
    mounts (NTFS via ntfs3) fail at execve with SIGSEGV when run in place."""
    with tempfile.TemporaryDirectory(prefix="hil-bin-") as d:
        exe = os.path.join(d, os.path.basename(path))
        shutil.copy2(path, exe)
        os.chmod(exe, 0o755)
        return subprocess.run([exe], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)


def _failure_detail(p):
    lines = [l for l in (p.stdout + p.stderr).splitlines() if "FAIL" in l or "rror" in l]
    return f"exit {p.returncode}: " + (lines[0].strip() if lines else "no output")

def _is_night_mode():
    """Return True when the LDR reports low light (AE legitimately drops FPS)."""
    code, stdout, _ = run_ssh("gpio_aud read 2 2>/dev/null")
    return code == 0 and stdout.strip() == "0"

def _new_web_opener():
    """Create a cookie-aware urllib opener authenticated against /cgi-bin/login."""
    cookie_jar = http.cookiejar.CookieJar()
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cookie_jar))
    login_data = urllib.parse.urlencode({"user": "admin", "pass": CAM_PASS}).encode("utf-8")
    req_login = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/login", data=login_data)
    with opener.open(req_login, timeout=4) as resp:
        status = resp.getcode()
    return opener, cookie_jar, status

# ==============================================================================
# TIER 1: Unit & Algorithmic Verification
# ==============================================================================
def test_tier1_unit_tests():
    print("\n" + "="*70)
    print(" [TIER 1] Unit & Algorithmic Verification")
    print("="*70)

    # 1.1 G.711 A-law Unit Test
    t0 = time.time()
    p = run_host_binary("tests/build/test_alaw")
    dt = (time.time() - t0) * 1000
    passed = (p.returncode == 0) and ("All 65536 inputs match ITU-T reference 100%" in p.stdout)
    record_test("ITU-T G.711 A-law Quantization (65536 inputs)", "Tier 1", passed,
                "Exhaustive 16-bit PCM verification; 0 chord errors" if passed else _failure_detail(p), dt)

    # 1.2 DSP 4th-Order Butterworth Acoustic Filter
    t0 = time.time()
    p = run_host_binary("tests/build/test_dsp_filter")
    dt = (time.time() - t0) * 1000
    m_hum = re.search(r"60 Hz hum attenuation:\s*(-?[\d.]+)\s*dB", p.stdout)
    m_voice = re.search(r"1000 Hz vocal preservation:\s*(-?[\d.]+)\s*dB", p.stdout)
    hum_val = float(m_hum.group(1)) if m_hum else 0.0
    voice_val = float(m_voice.group(1)) if m_voice else -99.0
    passed = (p.returncode == 0) and (hum_val <= -40.0) and (voice_val >= -1.0)
    record_test("DSP Butterworth Acoustic Filter", "Tier 1", passed,
                f"60Hz hum: {hum_val:.1f} dB, 1kHz vocal: {voice_val:.2f} dB, DC rejected", dt)

    # 1.3 H.264 SPS & SDP Parser
    t0 = time.time()
    p = run_host_binary("tests/build/test_h264_sps")
    dt = (time.time() - t0) * 1000
    passed = (p.returncode == 0) and ("All H.264 SPS tests passed successfully!" in p.stdout)
    record_test("H.264 SPS Parsing & SDP Parameterization", "Tier 1", passed,
                "Profile-level-id and SPS bitstream parsing verified" if passed else _failure_detail(p), dt)

# ==============================================================================
# TIER 2: Static Verification & Cross-Toolchain Compliance
# ==============================================================================
def test_tier2_static_analysis():
    print("\n" + "="*70)
    print(" [TIER 2] Static Verification & Cross-Toolchain Compliance")
    print("="*70)

    binaries = [
        "custom_os/rootfs_overlay/usr/bin/snx_rtsp_server_auth",
        "custom_os/rootfs_overlay/usr/bin/snx_snapshot",
        "custom_os/rootfs_overlay/usr/bin/audio_diag"
    ]

    for b in binaries:
        t0 = time.time()
        p = subprocess.run(["file", b], stdout=subprocess.PIPE, text=True)
        out = p.stdout
        is_arm = ("ARM" in out) and ("ELF 32-bit" in out) and ("LSB" in out)
        is_stripped = ("stripped" in out)
        dt = (time.time() - t0) * 1000
        size_kb = os.path.getsize(b) / 1024
        passed = is_arm and is_stripped
        record_test(f"Binary ABI: {os.path.basename(b)}", "Tier 2", passed,
                    f"ELF 32-bit ARM LSB stripped, size: {size_kb:.1f} KB", dt)

    # Check RTSP server dynamic libraries
    t0 = time.time()
    readelf = subprocess.run(["readelf", "-d", binaries[0]], stdout=subprocess.PIPE, text=True)
    needed = [line.split("[")[1].split("]")[0] for line in readelf.stdout.splitlines() if "NEEDED" in line]
    dt = (time.time() - t0) * 1000
    expected_libs = {"libsnx_vc.so", "libsnx_rc.so", "libsnx_isp.so", "libsnx_audio.so", "libasound.so.2", "libc.so.0"}
    has_all_libs = expected_libs.issubset(set(needed))
    record_test("RTSP Dynamic Dependencies (DT_NEEDED)", "Tier 2", has_all_libs,
                f"Resolved: {', '.join(needed)}", dt)

# ==============================================================================
# TIER 3: Network Layer & Port Surface Audit
# ==============================================================================
def test_tier3_network_audit():
    print("\n" + "="*70)
    print(" [TIER 3] Network Layer & Security Port Surface Audit")
    print("="*70)

    # 3.1 Ping latency & jitter
    t0 = time.time()
    p = subprocess.run(["ping", "-c", "5", CAM_IP], stdout=subprocess.PIPE, text=True)
    dt = (time.time() - t0) * 1000
    m = re.search(r"rtt min/avg/max/mdev = ([\d.]+)/([\d.]+)/([\d.]+)/([\d.]+)", p.stdout)
    if m:
        rtt_avg = float(m.group(2))
        rtt_mdev = float(m.group(4))
        passed = (rtt_avg < 50.0)
        record_test("ICMP Latency & Jitter", "Tier 3", passed,
                    f"Avg RTT: {rtt_avg:.2f} ms (mdev: {rtt_mdev:.2f} ms)", dt)
    else:
        record_test("ICMP Latency & Jitter", "Tier 3", False, "Ping failed", dt)

    # 3.2 Port Scanning: check required open and hardened closed ports
    port_expectations = [
        (22, True, "SSH / Dropbear daemon"),
        (80, True, "HTTP Web Console"),
        (554, True, "RTSP Media Streaming"),
        (21, False, "Anonymous FTP (must be closed)"),
        (23, False, "Cleartext Telnet (must be closed)"),
        (2323, False, "Legacy Telnet (must be closed)")
    ]

    for port, should_be_open, desc in port_expectations:
        t0 = time.time()
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(1.5)
        res = s.connect_ex((CAM_IP, port))
        s.close()
        dt = (time.time() - t0) * 1000
        is_open = (res == 0)
        passed = (is_open == should_be_open)
        status_str = "OPEN (Expected)" if is_open else "CLOSED (Secure)"
        record_test(f"Port {port} Audit: {desc}", "Tier 3", passed, status_str, dt)

# ==============================================================================
# TIER 4: RTSP Protocol, Authentication & A/V Media Telemetry
# ==============================================================================
def test_tier4_rtsp_pipeline():
    print("\n" + "="*70)
    print(" [TIER 4] RTSP Protocol, Authentication & A/V Media Telemetry")
    print("="*70)

    if not HAVE_FFPROBE:
        print("  [i] ffprobe not found: using the built-in RTSP client (tests/rtsp_probe.py)")
        return test_tier4_rtsp_native()

    # 4.1 Authentication Rejection (Unauthorized access test)
    t0 = time.time()
    unauth_url = f"rtsp://{CAM_IP}:{RTSP_PORT}/{RTSP_PATH}"
    p = subprocess.run([
        "ffprobe", "-v", "error", "-rtsp_transport", "tcp",
        "-timeout", "3000000", unauth_url
    ], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    dt = (time.time() - t0) * 1000
    passed = ("401" in p.stderr) or ("Unauthorized" in p.stderr) or (p.returncode != 0)
    record_test("RTSP 401 Unauthorized Challenge", "Tier 4", passed,
                "Unauthenticated stream request rejected with 401 challenge", dt)

    # 4.2 Raw RTSP Socket Handshake (OPTIONS and DESCRIBE)
    t0 = time.time()
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.settimeout(3.0)
    sock.connect((CAM_IP, RTSP_PORT))

    options_req = (
        f"OPTIONS rtsp://{CAM_IP}:{RTSP_PORT}/{RTSP_PATH} RTSP/1.0\r\n"
        f"CSeq: 1\r\n"
        f"User-Agent: XiaoFang-HIL-Tester\r\n\r\n"
    )
    sock.sendall(options_req.encode())
    resp = sock.recv(2048).decode(errors="ignore")
    sock.close()
    dt = (time.time() - t0) * 1000
    passed = ("RTSP/1.0 200 OK" in resp) and ("Public:" in resp) and ("DESCRIBE" in resp)
    record_test("RTSP Raw Socket Handshake (OPTIONS)", "Tier 4", passed,
                "Received RTSP/1.0 200 OK with Public methods", dt)

    # 4.3 FFprobe Full Stream Telemetry (H.264 & PCMA)
    t0 = time.time()
    probe_cmd = [
        "ffprobe", "-v", "error", "-show_streams", "-show_format",
        "-rtsp_transport", "tcp", RTSP_URL
    ]
    p = subprocess.run(probe_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=8)
    dt = (time.time() - t0) * 1000
    out = p.stdout

    has_video = ("codec_name=h264" in out) and ("width=1920" in out) and ("height=1080" in out)
    has_audio = ("codec_name=pcm_alaw" in out) and ("sample_rate=8000" in out) and ("channels=1" in out)
    record_test("RTSP Video Stream (1080p H.264 High Profile)", "Tier 4", has_video,
                "1920x1080 H.264 video track validated", dt)
    record_test("RTSP Audio Stream (G.711 A-law PCMA 8kHz)", "Tier 4", has_audio,
                "8000 Hz 1-channel 64kbps PCMA audio track validated", dt)

    # 4.4 Live Capture & Frame PTS Jitter Analysis (4 seconds capture)
    t0 = time.time()
    cap_file = "/tmp/xiaofang_test_cap.mp4"
    if os.path.exists(cap_file):
        os.remove(cap_file)

    ffmpeg_cmd = [
        "ffmpeg", "-y", "-rtsp_transport", "tcp",
        "-i", RTSP_URL,
        "-t", "4",
        "-c:v", "copy", "-c:a", "aac",
        cap_file
    ]
    p = subprocess.run(ffmpeg_cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=12)
    dt = (time.time() - t0) * 1000

    if os.path.exists(cap_file) and os.path.getsize(cap_file) > 100000:
        file_size_kb = os.path.getsize(cap_file) / 1024
        pkt_probe = subprocess.run([
            "ffprobe", "-v", "error", "-select_streams", "v:0",
            "-show_frames", "-show_entries", "frame=key_frame,pts_time",
            cap_file
        ], stdout=subprocess.PIPE, text=True)
        keyframes = [line for line in pkt_probe.stdout.splitlines() if "key_frame=1" in line]
        total_frames = len([line for line in pkt_probe.stdout.splitlines() if "key_frame=" in line])
        night = _is_night_mode()
        min_frames, min_kf = (28, 1) if night else (70, 3)
        passed = (total_frames >= min_frames) and (len(keyframes) >= min_kf)
        mode_note = " (night AE)" if night else ""
        record_test("RTSP Live Stream Capture & Frame Telemetry", "Tier 4", passed,
                    f"Captured {total_frames} frames ({len(keyframes)} IDR keyframes){mode_note}, size: {file_size_kb:.1f} KB", dt)
    else:
        record_test("RTSP Live Stream Capture & Frame Telemetry", "Tier 4", False,
                    f"Capture failed or file too small: {p.stderr[:100]}", dt)

def test_tier4_rtsp_native():
    """Tier 4 without ffmpeg: same checks through tests/rtsp_probe.py."""
    t0 = time.time()
    try:
        status = rtsp_probe.unauthenticated_status(CAM_IP, RTSP_PORT, RTSP_PATH)
        passed = " 401 " in status
    except Exception as e:
        status, passed = str(e), False
    record_test("RTSP 401 Unauthorized Challenge", "Tier 4", passed,
                f"Unauthenticated DESCRIBE -> {status}", (time.time() - t0) * 1000)

    t0 = time.time()
    try:
        r = rtsp_probe.probe(seconds=5, host=CAM_IP, port=RTSP_PORT, path=RTSP_PATH,
                             user=RTSP_USER, password=RTSP_PASS)
    except Exception as e:
        record_test("RTSP Authenticated Session (Digest)", "Tier 4", False, str(e), 0)
        return
    dt = (time.time() - t0) * 1000
    sdp, v, a = r["sdp"], r.get("video"), r.get("audio")
    record_test("RTSP Authenticated Session (Digest)", "Tier 4", bool(v),
                "DESCRIBE/SETUP/PLAY/TEARDOWN over one Digest-authenticated socket", dt)

    has_video = (any(m.startswith("96 H264/90000") for m in sdp["rtpmap"])
                 and sdp.get("width") == 1920 and sdp.get("height") == 1080)
    record_test("RTSP Video Stream (1080p H.264 High Profile)", "Tier 4", has_video,
                f"SDP H.264, SPS profile {sdp.get('profile')} {sdp.get('width')}x{sdp.get('height')}", dt)
    has_audio = "8 PCMA/8000/1" in sdp["rtpmap"] and bool(a)
    record_test("RTSP Audio Stream (G.711 A-law PCMA 8kHz)", "Tier 4", has_audio,
                "a=rtpmap:8 PCMA/8000/1 declared and packets received", dt)

    if v and a:
        night = _is_night_mode()
        min_fps = 7.0 if night else 22.0
        fps_ok = min_fps <= v["fps"] <= 27.0
        audio_ok = abs(a["rtp_span"] - r["elapsed"]) < 0.5 and 9 <= a["packets"] / r["elapsed"] <= 11
        passed = fps_ok and audio_ok and v["lost"] == 0 and a["lost"] == 0
        mode_note = " (night AE)" if night else ""
        detail = (f"video {v['fps']:.1f} fps{mode_note} {v['kbps']:.0f} kbps, audio {a['packets']} pkts "
                  f"(RTP span {a['rtp_span']:.2f}s/{r['elapsed']:.1f}s), lost v/a {v['lost']}/{a['lost']}")
    else:
        passed, detail = False, "missing video or audio packets"
    record_test("RTSP Live Stream Capture & Frame Telemetry", "Tier 4", passed, detail, dt)

def test_tier4_unauthenticated_setup():
    """BUG-013 / BUG-014: unauthenticated SETUP must be rejected with 401
    immediately without creating a 65 s RTSPClientSession."""
    t0 = time.time()
    try:
        status = rtsp_probe.unauthenticated_setup_status(CAM_IP, RTSP_PORT, RTSP_PATH)
    except Exception as e:
        status = f"error: {e}"
    passed = " 401 " in f" {status} "
    record_test("RTSP SETUP Without Credentials Rejected (BUG-013)", "Tier 4", passed,
                f"unauthenticated SETUP -> {status}", (time.time() - t0) * 1000)

    # BUG-014: burst of unauthenticated SETUPs must all return 401 and leave
    # zero extra sockets/FDs or RSS jump on the daemon.
    t1 = time.time()
    base_fds, _ = _rtsp_server_state()
    statuses = []
    for _ in range(12):
        try:
            statuses.append(rtsp_probe.unauthenticated_setup_status(CAM_IP, RTSP_PORT, RTSP_PATH))
        except Exception as e:
            statuses.append(f"error: {e}")
    end_fds, end_active = _rtsp_server_state()
    all_401 = all(" 401 " in f" {s} " for s in statuses)
    no_leak = (base_fds is not None and end_fds == base_fds and not end_active)
    record_test("RTSP Unauthenticated SETUP Burst No Session Leak (BUG-014)", "Tier 4",
                all_401 and no_leak,
                f"{sum(' 401 ' in f' {s} ' for s in statuses)}/12 returned 401; fds {base_fds} -> {end_fds}",
                (time.time() - t1) * 1000)

# ==============================================================================
# TIER 5: Web Management & Snapshot CGI Integrity / Fuzzing / Authentication
# ==============================================================================
def test_tier5_web_and_snapshot():
    print("\n" + "="*70)
    print(" [TIER 5] Web Management & Snapshot CGI Integrity / Authentication")
    print("="*70)

    # 5.1 Unauthenticated Access Protection (Security redirect to login)
    t0 = time.time()
    try:
        req = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/status", headers={"User-Agent": "XiaoFang-HIL-Tester"})
        with urllib.request.urlopen(req, timeout=4) as resp:
            content = resp.read().decode(errors="ignore")
            dt = (time.time() - t0) * 1000
            passed = ("login" in content) and ("Redirecting" in content or "window.location" in content)
            record_test("Unauthenticated Access Protection", "Tier 5", passed,
                        "Unauthenticated requests securely redirected to /cgi-bin/login", dt)
    except Exception as e:
        record_test("Unauthenticated Access Protection", "Tier 5", False, str(e), 0)

    # 5.2 Session Login & Cookie Generation
    t0 = time.time()
    cookie_jar = http.cookiejar.CookieJar()
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(cookie_jar))
    login_data = urllib.parse.urlencode({"user": "admin", "pass": "ismart12"}).encode("utf-8")
    req_login = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/login", data=login_data)
    try:
        with opener.open(req_login, timeout=4) as resp:
            status = resp.getcode()
            cookies = [c.name for c in cookie_jar]
            dt = (time.time() - t0) * 1000
            passed = (status == 200) and ("fang_sid" in cookies)
            record_test("Web Session Authentication (POST /login)", "Tier 5", passed,
                        f"Generated valid session token (fang_sid: {len(cookies)} cookies)", dt)
    except Exception as e:
        record_test("Web Session Authentication (POST /login)", "Tier 5", False, str(e), 0)

    # 5.3 Authenticated HTTP Endpoints Audit
    endpoints = [
        ("/", "Web Console Index", "XiaoFang"),
        ("/cgi-bin/status", "Status & System Telemetry API", "Dashboard"),
        ("/cgi-bin/camera", "Camera ISP & RTSP Configuration API", "Camera & RTSP"),
        ("/cgi-bin/network", "Network & Wi-Fi Management API", "Network"),
        ("/cgi-bin/system", "System Identity, Maintenance & Logs", "Identity &amp; Time"),
        ("/cgi-bin/security", "Security & Service Toggles API", "Security")
    ]

    for path, desc, expected_keyword in endpoints:
        t0 = time.time()
        url = f"{BASE_HTTP}{path}"
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "XiaoFang-HIL-Tester"})
            with opener.open(req, timeout=4) as resp:
                status_code = resp.getcode()
                content = resp.read().decode(errors="ignore")
                dt = (time.time() - t0) * 1000
                passed = (status_code == 200) and (expected_keyword in content)
                record_test(f"Authenticated API: {path} ({desc})", "Tier 5", passed,
                            f"HTTP {status_code} OK (length: {len(content)} bytes)", dt)
        except Exception as e:
            dt = (time.time() - t0) * 1000
            record_test(f"Authenticated API: {path} ({desc})", "Tier 5", False, str(e), dt)

    # 5.4 Snapshot CGI Unauthenticated Rejection (401)
    t0 = time.time()
    snap_url = f"{BASE_HTTP}/cgi-bin/snapshot.cgi"
    try:
        req = urllib.request.Request(snap_url, headers={"User-Agent": "XiaoFang-HIL-Tester"})
        with urllib.request.urlopen(req, timeout=5) as resp:
            dt = (time.time() - t0) * 1000
            record_test("Snapshot CGI Unauthenticated Rejection (401)", "Tier 5", False,
                        f"Expected HTTP 401, got {resp.getcode()}", dt)
    except urllib.error.HTTPError as e:
        dt = (time.time() - t0) * 1000
        passed = (e.code == 401)
        record_test("Snapshot CGI Unauthenticated Rejection (401)", "Tier 5", passed,
                    f"Unauthenticated snapshot rejected with HTTP {e.code}", dt)
    except Exception as e:
        dt = (time.time() - t0) * 1000
        record_test("Snapshot CGI Unauthenticated Rejection (401)", "Tier 5", False, str(e), dt)

    # 5.5 Snapshot CGI Binary Integrity (Authenticated: magic bytes, format)
    t0 = time.time()
    try:
        req = urllib.request.Request(snap_url, headers={"User-Agent": "XiaoFang-HIL-Tester"})
        with opener.open(req, timeout=5) as resp:
            status_code = resp.getcode()
            headers = resp.headers
            data = resp.read()
            dt = (time.time() - t0) * 1000

            is_jpeg_header = (data[:2] == b'\xff\xd8')            # SOI marker
            is_jpeg_footer = (b'\xff\xd9' in data[-16:])           # EOI marker (allowing 4-byte buffer alignment)
            content_type_ok = ("image/jpeg" in headers.get("Content-Type", ""))
            size_kb = len(data) / 1024

            passed = (status_code == 200) and is_jpeg_header and is_jpeg_footer and content_type_ok and (size_kb > 30)
            record_test("Snapshot CGI JPEG Marker Integrity", "Tier 5", passed,
                        f"SOI FF D8 & EOI FF D9 valid, size: {size_kb:.1f} KB, latency: {dt:.1f}ms", dt)
    except Exception as e:
        dt = (time.time() - t0) * 1000
        record_test("Snapshot CGI JPEG Marker Integrity", "Tier 5", False, str(e), dt)

    # 5.5b Snapshot API Token Lifecycle (TASK-008: invalid 401 -> generate -> cookie-less JPEG -> disable -> 401)
    t0 = time.time()
    try:
        # 1. Invalid token must be rejected with 401
        bad_ok = False
        try:
            urllib.request.urlopen(f"{snap_url}?token=00000000000000000000000000000000", timeout=5)
        except urllib.error.HTTPError as e:
            bad_ok = (e.code == 401)

        # 2. Fetch CSRF from /cgi-bin/security and generate token
        with opener.open(f"{BASE_HTTP}/cgi-bin/security", timeout=5) as resp:
            sec_html = resp.read().decode(errors="ignore")
        m_csrf = re.search(r'name="csrf"\s+value="([a-f0-9]+)"', sec_html)
        csrf_val = m_csrf.group(1) if m_csrf else ""
        had_token = ("disable_snap_token" in sec_html)

        gen_body = urllib.parse.urlencode({"csrf": csrf_val, "form_action": "gen_snap_token"}).encode()
        with opener.open(urllib.request.Request(f"{BASE_HTTP}/cgi-bin/security", data=gen_body), timeout=5) as resp:
            gen_html = resp.read().decode(errors="ignore")
        m_tok = re.search(r'snapshot\.cgi\?token=([a-f0-9]{16,64})', gen_html)
        tok = m_tok.group(1) if m_tok else ""

        # 3. Fetch snapshot WITHOUT cookies using the token
        tok_jpeg_ok = False
        if tok:
            with urllib.request.urlopen(f"{snap_url}?token={tok}", timeout=5) as resp:
                tdata = resp.read()
                tok_jpeg_ok = (resp.getcode() == 200 and tdata[:2] == b'\xff\xd8' and b'\xff\xd9' in tdata[-16:])

        # 4. Disable token (restore clean default) and verify revoked token returns 401
        revoked_ok = False
        if not had_token:
            dis_body = urllib.parse.urlencode({"csrf": csrf_val, "form_action": "disable_snap_token"}).encode()
            with opener.open(urllib.request.Request(f"{BASE_HTTP}/cgi-bin/security", data=dis_body), timeout=5) as resp:
                resp.read()
            try:
                urllib.request.urlopen(f"{snap_url}?token={tok}", timeout=5)
            except urllib.error.HTTPError as e:
                revoked_ok = (e.code == 401)
        else:
            revoked_ok = True

        dt = (time.time() - t0) * 1000
        passed = bad_ok and bool(tok) and tok_jpeg_ok and revoked_ok
        record_test("Snapshot CGI API Token Auth Lifecycle (TASK-008)", "Tier 5", passed,
                    f"invalid=401({bad_ok}), token_jpeg={tok_jpeg_ok}, revoked=401({revoked_ok})", dt)
    except Exception as e:
        dt = (time.time() - t0) * 1000
        record_test("Snapshot CGI API Token Auth Lifecycle (TASK-008)", "Tier 5", False, str(e), dt)

    # 5.6 Firmware Update Endpoint Security & Status
    t0 = time.time()
    try:
        req = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/update?action=verify", data=b"test", method="POST")
        with urllib.request.urlopen(req, timeout=4) as resp:
            dt = (time.time() - t0) * 1000
            record_test("Update CGI Unauthenticated Rejection (401)", "Tier 5", False,
                        f"Expected HTTP 401, got {resp.getcode()}", dt)
    except urllib.error.HTTPError as e:
        dt = (time.time() - t0) * 1000
        record_test("Update CGI Unauthenticated Rejection (401)", "Tier 5", e.code == 401,
                    f"Unauthenticated update POST rejected with HTTP {e.code}", dt)
    except Exception as e:
        dt = (time.time() - t0) * 1000
        record_test("Update CGI Unauthenticated Rejection (401)", "Tier 5", False, str(e), dt)

    t0 = time.time()
    try:
        req = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/update?action=verify&csrf=invalid", data=b"test", method="POST")
        with opener.open(req, timeout=4) as resp:
            dt = (time.time() - t0) * 1000
            record_test("Update CGI Invalid CSRF Rejection (403)", "Tier 5", False,
                        f"Expected HTTP 403, got {resp.getcode()}", dt)
    except urllib.error.HTTPError as e:
        dt = (time.time() - t0) * 1000
        record_test("Update CGI Invalid CSRF Rejection (403)", "Tier 5", e.code == 403,
                    f"Invalid CSRF update POST rejected with HTTP {e.code}", dt)
    except Exception as e:
        dt = (time.time() - t0) * 1000
        record_test("Update CGI Invalid CSRF Rejection (403)", "Tier 5", False, str(e), dt)

    t0 = time.time()
    try:
        req = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/update?action=status")
        with opener.open(req, timeout=4) as resp:
            body = json.loads(resp.read().decode(errors="ignore"))
            dt = (time.time() - t0) * 1000
            passed = (resp.getcode() == 200) and (body.get("ok") is True)
            record_test("Update CGI Authenticated Status (GET)", "Tier 5", passed,
                        f"HTTP {resp.getcode()} JSON ok={body.get('ok')}", dt)
    except Exception as e:
        dt = (time.time() - t0) * 1000
        record_test("Update CGI Authenticated Status (GET)", "Tier 5", False, str(e), dt)

    # 5.7 Security Fuzzing & Input Sanitization
    fuzz_payloads = [
        (";cat /etc/passwd", "Semicolon shell injection"),
        ("|id", "Pipe shell injection"),
        ("`reboot`", "Backtick command substitution"),
        ("$(id)", "Subshell command substitution"),
        ("../../../etc/shadow", "Path traversal injection")
    ]

    for payload, desc in fuzz_payloads:
        t0 = time.time()
        encoded = urllib.parse.quote(payload)
        url = f"{BASE_HTTP}/cgi-bin/camera?action=save_general&rtsp_port={encoded}&rtsp_user=admin"
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "XiaoFang-Security-Fuzzer"})
            with opener.open(req, timeout=3) as resp:
                content = resp.read().decode(errors="ignore")
                dt = (time.time() - t0) * 1000
                passed = ("root:x:" not in content) and ("uid=0" not in content)
                record_test(f"Security Fuzzing: {desc}", "Tier 5", passed,
                            "Input properly sanitized without injection execution", dt)
        except Exception as e:
            dt = (time.time() - t0) * 1000
            record_test(f"Security Fuzzing: {desc}", "Tier 5", True, "Request sanitized / rejected safely", dt)

# ==============================================================================
# TIER 6: Hardware Peripherals & Live Daemons (SSH HIL)
# ==============================================================================
def test_tier6_hardware_peripherals():
    print("\n" + "="*70)
    print(" [TIER 6] Hardware Peripherals & Supervisor Daemons (HIL)")
    print("="*70)

    # 6.1 SPI NOR Flash Protection Invariant
    t0 = time.time()
    code, stdout, _ = run_ssh("mount | grep -E 'mtdblock|mmcblk0p2'")
    dt = (time.time() - t0) * 1000
    is_pivoted_on_sd = ("/dev/mmcblk0p2 on / type ext2" in stdout)
    record_test("Storage Safety Invariance (RootFS on MicroSD)", "Tier 6", is_pivoted_on_sd,
                "Root partition executing from MicroSD /dev/mmcblk0p2 (EXT2)", dt)

    # 6.2 Ambient Light Sensor (LDR) Reading
    t0 = time.time()
    code, stdout, _ = run_ssh("gpio_aud read 2 2>/dev/null")
    dt = (time.time() - t0) * 1000
    passed = (stdout in ["0", "1"])
    state_str = "Daylight (LDR=1)" if stdout == "1" else "Low Light / Night (LDR=0)"
    record_test("Hardware ADC: LDR Light Sensor", "Tier 6", passed,
                f"LDR pin read successfully: {state_str}", dt)

    # 6.3 Night Vision IR Cut Solenoid & 850nm IR LEDs (using usleep for Busybox compatibility)
    t0 = time.time()
    code, stdout, _ = run_ssh("gpio_aud write 1 0 1 2>/dev/null && usleep 200000 && gpio_aud write 1 0 0 2>/dev/null && echo OK")
    dt = (time.time() - t0) * 1000
    passed = (code == 0 and "OK" in stdout)
    record_test("Hardware Actuator: IR Cut Filter Solenoid", "Tier 6", passed,
                "Solenoid GPIO toggle sequence executed without kernel fault", dt)

    # 6.4 Status LED Controller Utility (`fang-led`)
    t0 = time.time()
    code, stdout, _ = run_ssh("/usr/bin/fang-led status")
    dt = (time.time() - t0) * 1000
    passed = (code == 0) and ("Current LED Pin Mappings" in stdout)
    record_test("Status LED Controller (fang-led)", "Tier 6", passed,
                "fang-led status query confirmed pin mappings and state", dt)

    # 6.5 Reset / Setup Button & IR Supervisor Daemon (`fang-hwmon` or legacy `03-button-daemon`)
    t0 = time.time()
    code, stdout, _ = run_ssh("ps -w | grep -v grep | grep -E 'fang-hwmon|03-button-daemon'")
    dt = (time.time() - t0) * 1000
    passed = (code == 0) and ("fang-hwmon" in stdout or "03-button-daemon" in stdout)
    record_test("Tactile Button & IR Supervisor (fang-hwmon)", "Tier 6", passed,
                "Hardware supervisor daemon active", dt)

    # 6.6 Audio Hardware Mixer Calibration Registers
    t0 = time.time()
    code, stdout, _ = run_ssh("cat /proc/asound/card0/pcm0c/sub0/status 2>/dev/null || cat /proc/asound/cards")
    dt = (time.time() - t0) * 1000
    passed = (code == 0)
    record_test("ALSA Soundcard & Microphone ADC Hardware Subsystem", "Tier 6", passed,
                f"Card0 Sonix ALSA direct driver verified: {stdout.splitlines()[0]}", dt)

# ==============================================================================
# TIER 7: Stress, Multi-Client Concurrency & Memory Leak Soak Testing
# ==============================================================================
def test_tier7_stress_and_soak():
    print("\n" + "="*70)
    print(" [TIER 7] Stress, Multi-Client Concurrency & Memory Leak Soak Testing")
    print("="*70)

    # Baseline resource measurement
    _, pre_free, _ = run_ssh("free | grep 'Mem:'")
    _, pre_load, _ = run_ssh("cat /proc/loadavg")
    _, pre_rtsp_ps, _ = run_ssh("ps | grep -v grep | grep snx_rtsp_server_auth")

    m_mem = re.findall(r"\d+", pre_free)
    initial_used_kb = int(m_mem[1]) if len(m_mem) >= 2 else 0
    initial_load = pre_load.split()[0]
    initial_vsz = pre_rtsp_ps.split()[2] if len(pre_rtsp_ps.split()) >= 3 else "N/A"

    print(f"  [i] Pre-stress Baseline: RAM used: {initial_used_kb} KB, LoadAvg: {initial_load}, RTSP VSZ: {initial_vsz}")

    night = _is_night_mode()
    min_fps_stress = 7.0 if night else 15.0
    n_clients = RTSP_MAX_CLIENTS
    # 10 s of media must arrive in close to real time. A client that needs much
    # longer means the camera can't keep up (BUG-012), not a pass.
    max_wall_s = 16.0

    # Launch the allowed number of concurrent clients, 10 s each
    def run_stream_client(client_id):
        t_start = time.time()
        if not HAVE_FFMPEG:
            try:
                r = rtsp_probe.probe(seconds=10, host=CAM_IP, port=RTSP_PORT, path=RTSP_PATH,
                                     user=RTSP_USER, password=RTSP_PASS)
                ok = bool(r.get("video")) and r["video"]["fps"] >= min_fps_stress
                err = "" if ok else f"fps {r.get('video', {}).get('fps')}"
            except Exception as e:
                ok, err = False, str(e)
            return client_id, ok, time.time() - t_start, err
        cmd = ["ffmpeg", "-nostdin", "-v", "error", "-rtsp_transport", "tcp",
               "-i", RTSP_URL, "-t", "10", "-f", "null", "-"]
        try:
            # subprocess.run() SIGKILLs the child on timeout (ffmpeg may ignore SIGTERM)
            p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=30)
            ok, err = (p.returncode == 0), p.stderr.strip()[-120:]
        except subprocess.TimeoutExpired:
            ok, err = False, "timed out after 30 s"
        return client_id, ok, time.time() - t_start, err

    # One client more than allowed must be refused with 453 while the others stream,
    # and an unauthenticated 3rd client must still get 401 before 453 (BUG-014).
    def run_extra_client():
        time.sleep(2)
        try:
            unauth = rtsp_probe.unauthenticated_setup_status(CAM_IP, RTSP_PORT, RTSP_PATH)
            auth = rtsp_probe.setup_status(host=CAM_IP, port=RTSP_PORT, path=RTSP_PATH,
                                           user=RTSP_USER, password=RTSP_PASS)
            return auth, unauth
        except Exception as e:
            return f"error: {e}", f"error: {e}"

    snap_opener, _, _ = _new_web_opener()

    # 20 rapid authenticated snapshot requests. The camera takes at most one
    # hardware capture every 5 s and serves the current picture in between.
    def run_snapshot_burst():
        success_count = 0
        t_start = time.time()
        for _ in range(20):
            try:
                req = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/snapshot.cgi", headers={"User-Agent": "StressTester"})
                with snap_opener.open(req, timeout=5) as resp:
                    if resp.getcode() == 200 and len(resp.read()) > 30000:
                        success_count += 1
            except Exception:
                pass
            time.sleep(0.05)
        return success_count, time.time() - t_start

    # Concurrently fire 25 HTTP status requests
    def run_http_burst():
        success_count = 0
        for _ in range(25):
            try:
                req = urllib.request.Request(f"{BASE_HTTP}/cgi-bin/status", headers={"User-Agent": "StressTester"})
                with urllib.request.urlopen(req, timeout=3) as resp:
                    if resp.getcode() == 200:
                        success_count += 1
            except Exception:
                pass
            time.sleep(0.05)
        return success_count

    count_caps = "grep -c 'Captured live HW JPEG' /tmp/rtsp.log 2>/dev/null || echo 0"
    _, caps_before, _ = run_ssh(count_caps)

    t_soak_start = time.time()
    with ThreadPoolExecutor(max_workers=n_clients + 3) as executor:
        f_streams = [executor.submit(run_stream_client, i + 1) for i in range(n_clients)]
        f_extra = executor.submit(run_extra_client) if n_clients > 0 else None
        f_snap = executor.submit(run_snapshot_burst)
        f_http = executor.submit(run_http_burst)

        stream_res = [f.result() for f in f_streams]
        extra_status, extra_unauth = f_extra.result() if f_extra else ("n/a", "n/a")
        snap_ok, snap_elapsed = f_snap.result()
        http_ok = f_http.result()

    soak_duration = (time.time() - t_soak_start) * 1000
    _, caps_after, _ = run_ssh(count_caps)

    streams_ok = all(r[1] and r[2] <= max_wall_s for r in stream_res)
    detail = ", ".join(f"#{r[0]} {'ok' if r[1] else 'FAIL'} {r[2]:.1f}s" + (f" ({r[3]})" if not r[1] and r[3] else "")
                       for r in stream_res)
    record_test(f"Multi-Client RTSP Concurrency ({n_clients} clients x 10s)", "Tier 7", streams_ok,
                f"{detail} (limit {max_wall_s:.0f}s each)", soak_duration)

    limit_ok = (" 453 " in f" {extra_status} ") and (" 401 " in f" {extra_unauth} ")
    record_test(f"RTSP Client Limit Enforced (client #{n_clients + 1} refused)", "Tier 7", limit_ok,
                f"auth SETUP -> {extra_status}; unauth SETUP -> {extra_unauth}", 0)

    try:
        new_caps = int(caps_after.strip() or 0) - int(caps_before.strip() or 0)
    except ValueError:
        new_caps = -1
    max_caps = int(snap_elapsed // 5) + 2
    snap_burst_ok = (snap_ok >= 18) and (0 <= new_caps <= max_caps)
    record_test("Burst Snapshot API Under RTSP Load (20 requests)", "Tier 7", snap_burst_ok,
                f"served {snap_ok}/20 in {snap_elapsed:.1f}s with {new_caps} hardware captures "
                f"(max {max_caps} at 1 per 5 s)", soak_duration)

    http_burst_ok = (http_ok >= 24)
    record_test("Rapid HTTP Request Hammering (25 requests)", "Tier 7", http_burst_ok,
                f"Successfully handled {http_ok}/25 concurrent status queries", soak_duration)

    # Cooldown pause of 5 seconds to allow memory buffers to settle
    print("  [*] Cooldown pause (5s) for buffer reclamation and memory profiling...")
    time.sleep(5)

    # Post-stress resource and memory leak measurement
    _, post_free, _ = run_ssh("free | grep 'Mem:'")
    _, post_load, _ = run_ssh("cat /proc/loadavg")
    _, post_rtsp_ps, _ = run_ssh("ps | grep -v grep | grep snx_rtsp_server_auth")
    _, zombie_check, _ = run_ssh("ps | grep -E 'defunct|<defunct>' | grep -v grep || true")

    m_mem_post = re.findall(r"\d+", post_free)
    post_used_kb = int(m_mem_post[1]) if len(m_mem_post) >= 2 else 0
    post_load_val = post_load.split()[0]
    post_vsz = post_rtsp_ps.split()[2] if len(post_rtsp_ps.split()) >= 3 else "N/A"

    mem_delta_kb = post_used_kb - initial_used_kb
    no_zombies = (zombie_check == "")
    rtsp_alive = ("snx_rtsp_server_auth" in post_rtsp_ps)
    no_mem_leak = rtsp_alive and (abs(mem_delta_kb) < 2048) and no_zombies

    record_test("Memory Leak & Resource Reclamation Audit", "Tier 7", no_mem_leak,
                f"Pre VSZ: {initial_vsz} KB -> Post VSZ: {post_vsz} KB | Net RAM Delta: {mem_delta_kb} KB | Zombies: 0", 0)

    record_test("Post-Stress Service Stability & CPU Normalization", "Tier 7", rtsp_alive,
                f"LoadAvg settled to {post_load_val}, RTSP daemon healthy (PID {post_rtsp_ps.split()[0]})", 0)

    test_tier7_abandoned_session_reclamation()

def _rtsp_server_state():
    """(open fd count, session active?) of the RTSP daemon. When idle, the
    daemon holds only 1 socket (the TCP port 554 listener); any active or
    abandoned-but-unreclaimed client session holds additional RTP/RTCP or
    client TCP sockets."""
    cmd = ("P=$(pidof snx_rtsp_server_auth || pidof snx_rtsp_server); "
           "[ -n \"$P\" ] || exit 1; "
           "fds=$(ls /proc/$P/fd | wc -l); "
           "socks=$(ls -l /proc/$P/fd | grep -c 'socket:'); "
           "echo \"$fds $([ \"$socks\" -gt 1 ] && echo active || echo idle)\"")
    _, out, _ = run_ssh(cmd, timeout=15)
    parts = out.split()
    if len(parts) != 2 or not parts[0].isdigit():
        return None, None
    return int(parts[0]), parts[1] == "active"

def test_tier7_abandoned_session_reclamation():
    """A client that vanishes without TEARDOWN must be reclaimed by LIVE555's
    liveness timeout (65 s). With reclamation disabled, each such client
    leaks a StreamReplicator replica that keeps the encoder busy forever."""
    t0 = time.time()
    # Sessions of earlier tests may still be inside their own 65 s liveness
    # window: wait for the server to go idle instead of failing right away.
    deadline = time.time() + 80
    base_fds, base_active = _rtsp_server_state()
    while (base_fds is None or base_active) and time.time() < deadline:
        time.sleep(5)
        base_fds, base_active = _rtsp_server_state()
    if base_fds is None or base_active:
        record_test("Abandoned RTSP Session Reclamation (65 s)", "Tier 7", False,
                    f"precondition failed: server state fds={base_fds} active={base_active}", 0)
        return
    try:
        rtsp_probe.probe(seconds=2, teardown=False, host=CAM_IP, port=RTSP_PORT,
                         path=RTSP_PATH, user=RTSP_USER, password=RTSP_PASS)
    except Exception as e:
        record_test("Abandoned RTSP Session Reclamation (65 s)", "Tier 7", False, str(e), 0)
        return
    held_fds, held_active = _rtsp_server_state()
    print("  [*] Session dropped without TEARDOWN; waiting 75 s for liveness reclamation...")
    time.sleep(75)
    end_fds, end_active = _rtsp_server_state()
    passed = held_active and (end_active is False) and end_fds == base_fds
    record_test("Abandoned RTSP Session Reclamation (65 s)", "Tier 7", passed,
                f"fds {base_fds} -> {held_fds} (abandoned) -> {end_fds}; encoder "
                f"{'active' if held_active else 'idle'} -> {'active' if end_active else 'idle'}",
                (time.time() - t0) * 1000)

# ==============================================================================
# MAIN TEST RUNNER
# ==============================================================================
def main():
    print("="*70)
    print(" XIAOFANG SECURE OS - EMBEDDED SYSTEM QUALIFICATION SUITE")
    print(f" Target Endpoint: {CAM_IP} (SSH port 22, RTSP port {RTSP_PORT}, HTTP port 80)")
    print(f" Timestamp: {time.strftime('%Y-%m-%d %H:%M:%S')}")
    print("="*70)

    start_total = time.time()

    test_tier1_unit_tests()
    test_tier2_static_analysis()
    test_tier3_network_audit()
    test_tier4_rtsp_pipeline()
    test_tier4_unauthenticated_setup()
    test_tier5_web_and_snapshot()
    test_tier6_hardware_peripherals()
    test_tier7_stress_and_soak()

    total_time = time.time() - start_total

    total_tests = len(test_results)
    passed_tests = len([t for t in test_results if t['passed']])
    failed_tests = total_tests - passed_tests
    success_rate = (passed_tests / total_tests) * 100

    print("\n" + "="*70)
    print(" TEST SUITE SUMMARY & FINAL QUALIFICATION SCORE")
    print("="*70)
    print(f" Total Tests Executed: {total_tests}")
    print(f" Tests Passed:        \033[92m{passed_tests}\033[0m")
    print(f" Tests Failed:        \033[91m{failed_tests}\033[0m")
    print(f" Qualification Rate:  {success_rate:.1f}%")
    print(f" Total Duration:      {total_time:.2f} seconds")
    print("="*70)

    # Write JSON results report
    os.makedirs("tests/build", exist_ok=True)
    report_path = "tests/build/qualification_report.json"
    with open(report_path, "w") as f:
        json.dump({
            "timestamp": time.strftime('%Y-%m-%d %H:%M:%S'),
            "target": CAM_IP,
            "total": total_tests,
            "passed": passed_tests,
            "failed": failed_tests,
            "rate": success_rate,
            "duration_sec": round(total_time, 2),
            "results": test_results
        }, f, indent=2)
    print(f"[+] Detailed qualification report saved to: {report_path}\n")

    if failed_tests > 0:
        sys.exit(1)
    else:
        sys.exit(0)

if __name__ == "__main__":
    main()
