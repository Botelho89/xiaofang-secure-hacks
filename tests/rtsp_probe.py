#!/usr/bin/env python3
"""
rtsp_probe.py - Dependency-free RTSP client for XiaoFang stream validation.

Speaks just enough RTSP (Digest auth, RTP over TCP interleaved) to validate
the camera without ffmpeg/ffprobe/GStreamer:

  * SDP checks (H.264 + PCMA/8000/1) and resolution decoded from the SPS
  * per-track packet rate, bitrate, frame rate (RTP marker bit), sequence
    gaps and RTP timestamp continuity
  * keep-alive behaviour (GET_PARAMETER) for long sessions
  * abandoned sessions (PLAY, then drop the socket without TEARDOWN)

CLI examples:
  python3 tests/rtsp_probe.py                      # 10 s stream report
  python3 tests/rtsp_probe.py --seconds 100 --keepalive 30
  python3 tests/rtsp_probe.py --abandon            # leave a session behind

Used as a module by tests/hil_test_suite.py when ffprobe/ffmpeg are missing.
"""

import argparse
import base64
import hashlib
import os
import re
import socket
import struct
import sys
import time

DEFAULTS = dict(
    host=os.environ.get("CAM_IP", "192.168.10.110"),
    port=int(os.environ.get("RTSP_PORT", "554")),
    path=os.environ.get("RTSP_PATH", "unicast"),
    user=os.environ.get("RTSP_USER", "admin"),
    password=os.environ.get("RTSP_PASS", "ismart12"),
)


class RtspError(Exception):
    pass


class RtspClient:
    """Single-socket RTSP client. Digest nonces are per connection in
    LIVE555, so every request of a session must use the same socket."""

    def __init__(self, host, port, path, user=None, password=None, timeout=8.0):
        self.host, self.port = host, port
        self.user, self.password = user, password
        self.url = f"rtsp://{host}:{port}/{path.lstrip('/')}"
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.buf = b""
        self.cseq = 0
        self.realm = self.nonce = None
        self.session = None
        self.content_base = self.url
        self.tracks = []

    # -- transport ---------------------------------------------------------
    def _recv_more(self):
        chunk = self.sock.recv(65536)
        if not chunk:
            raise RtspError("connection closed by server")
        self.buf += chunk

    def _take(self, n):
        while len(self.buf) < n:
            self._recv_more()
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def _read_response(self):
        # Interleaved RTP ('$' frames) may arrive before the RTSP reply.
        while True:
            while len(self.buf) < 4:
                self._recv_more()
            if self.buf[0] != 0x24:
                break
            ln = struct.unpack(">H", self.buf[2:4])[0]
            self._take(4 + ln)
        while b"\r\n\r\n" not in self.buf:
            self._recv_more()
        head, _, self.buf = self.buf.partition(b"\r\n\r\n")
        m = re.search(rb"Content-Length:\s*(\d+)", head, re.I)
        body = self._take(int(m.group(1))) if m else b""
        head = head.decode(errors="replace")
        return head.splitlines()[0], head, body.decode(errors="replace")

    def _auth_header(self, method, uri):
        if not (self.nonce and self.user is not None):
            return ""
        ha1 = hashlib.md5(f"{self.user}:{self.realm}:{self.password}".encode()).hexdigest()
        ha2 = hashlib.md5(f"{method}:{uri}".encode()).hexdigest()
        resp = hashlib.md5(f"{ha1}:{self.nonce}:{ha2}".encode()).hexdigest()
        return (f'Authorization: Digest username="{self.user}", realm="{self.realm}", '
                f'nonce="{self.nonce}", uri="{uri}", response="{resp}"\r\n')

    def request(self, method, uri=None, headers="", retry_auth=True):
        uri = uri or self.url
        self.cseq += 1
        if self.session and "Session:" not in headers:
            headers += f"Session: {self.session}\r\n"
        msg = (f"{method} {uri} RTSP/1.0\r\nCSeq: {self.cseq}\r\n"
               f"User-Agent: XiaoFang-rtsp-probe\r\n"
               f"{self._auth_header(method, uri)}{headers}\r\n")
        self.sock.sendall(msg.encode())
        status, head, body = self._read_response()
        if " 401 " in status and retry_auth and self.user is not None and not self.nonce:
            m = re.search(r'Digest realm="([^"]+)",\s*nonce="([^"]+)"', head)
            if m:
                self.realm, self.nonce = m.groups()
                return self.request(method, uri, headers, retry_auth=False)
        return status, head, body

    # -- RTSP verbs --------------------------------------------------------
    def describe(self):
        status, head, sdp = self.request("DESCRIBE", headers="Accept: application/sdp\r\n")
        if " 200 " not in status:
            raise RtspError(f"DESCRIBE failed: {status}")
        m = re.search(r"Content-Base:\s*(\S+)", head)
        if m:
            self.content_base = m.group(1)
        self.tracks = re.findall(r"a=control:(track\d+)", sdp)
        return sdp

    def setup_all(self):
        for i, track in enumerate(self.tracks):
            transport = f"Transport: RTP/AVP/TCP;unicast;interleaved={2 * i}-{2 * i + 1}\r\n"
            status, head, _ = self.request("SETUP", self.content_base + track, transport)
            if " 200 " not in status:
                raise RtspError(f"SETUP {track} failed: {status}")
            self.session = re.search(r"Session:\s*([^;\r\n]+)", head).group(1)

    def play(self):
        status, _, _ = self.request("PLAY", self.content_base, "Range: npt=0.000-\r\n")
        if " 200 " not in status:
            raise RtspError(f"PLAY failed: {status}")

    def send_keepalive(self):
        # Fire-and-forget: the reply is skipped by read_rtp() as non-'$' bytes.
        self.cseq += 1
        uri = self.content_base
        msg = (f"GET_PARAMETER {uri} RTSP/1.0\r\nCSeq: {self.cseq}\r\n"
               f"{self._auth_header('GET_PARAMETER', uri)}Session: {self.session}\r\n\r\n")
        self.sock.sendall(msg.encode())

    def teardown(self):
        try:
            self.request("TEARDOWN", self.content_base)
        except (OSError, RtspError):
            pass

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass

    # -- media -------------------------------------------------------------
    def read_rtp(self, seconds, keepalive=None):
        """Read interleaved RTP for `seconds`, return per-channel stats."""
        stats = {}
        t0 = time.time()
        next_ka = t0 + keepalive if keepalive else None
        while time.time() - t0 < seconds:
            if next_ka and time.time() >= next_ka:
                self.send_keepalive()
                next_ka += keepalive
            head = self._take(4)
            if head[0] != 0x24:            # stray RTSP reply text: resync
                self.buf = head[1:] + self.buf
                continue
            ch, ln = head[1], struct.unpack(">H", head[2:4])[0]
            pkt = self._take(ln)
            if ch % 2 or ln < 12:          # odd channels carry RTCP
                continue
            seq, ts = struct.unpack(">HI", pkt[2:8])
            st = stats.setdefault(ch, dict(pt=pkt[1] & 0x7F, packets=0, bytes=0,
                                           frames=0, lost=0, first_ts=ts, last_seq=None))
            st["packets"] += 1
            st["bytes"] += ln
            st["frames"] += pkt[1] >> 7
            if st["last_seq"] is not None:
                st["lost"] += (seq - st["last_seq"] - 1) % 65536
            st["last_seq"], st["last_ts"] = seq, ts
        elapsed = time.time() - t0
        for st in stats.values():
            clock = 90000 if st["pt"] == 96 else 8000
            st["rtp_span"] = ((st.pop("last_ts") - st.pop("first_ts")) & 0xFFFFFFFF) / clock
            st["kbps"] = st["bytes"] * 8 / elapsed / 1000
            st["fps"] = st["frames"] / elapsed
            st.pop("last_seq")
        return elapsed, stats


# -- SDP / SPS helpers -----------------------------------------------------
class _Bits:
    def __init__(self, data):
        self.data, self.pos = data, 0

    def u(self, n):
        v = 0
        for _ in range(n):
            byte = self.data[self.pos >> 3]
            v = (v << 1) | ((byte >> (7 - (self.pos & 7))) & 1)
            self.pos += 1
        return v

    def ue(self):
        zeros = 0
        while self.u(1) == 0:
            zeros += 1
        return (1 << zeros) - 1 + self.u(zeros)

    def se(self):
        k = self.ue()
        return (k + 1) // 2 if k & 1 else -(k // 2)


def sps_resolution(sps_b64):
    """Decode width/height from a base64 H.264 SPS (sprop-parameter-sets)."""
    raw = base64.b64decode(sps_b64 + "=" * (-len(sps_b64) % 4))
    rbsp = re.sub(b"\x00\x00\x03", b"\x00\x00", raw[1:])   # drop emulation bytes
    b = _Bits(rbsp)
    profile = b.u(8)
    b.u(16)                                    # constraint flags + level
    b.ue()                                     # seq_parameter_set_id
    chroma = 1
    if profile in (100, 110, 122, 244, 44, 83, 86, 118, 128, 138, 139, 134, 135):
        chroma = b.ue()
        if chroma == 3:
            b.u(1)
        b.ue(); b.ue(); b.u(1)                 # bit depths, qpprime bypass
        if b.u(1):                             # scaling matrices
            for i in range(12 if chroma == 3 else 8):
                if b.u(1):
                    last = nxt = 8
                    for _ in range(16 if i < 6 else 64):
                        if nxt:
                            nxt = (last + b.se() + 256) % 256
                        last = nxt or last
    b.ue()                                     # log2_max_frame_num
    poc_type = b.ue()
    if poc_type == 0:
        b.ue()
    elif poc_type == 1:
        b.u(1); b.se(); b.se()
        for _ in range(b.ue()):
            b.se()
    b.ue(); b.u(1)                             # max refs, gaps allowed
    w_mbs, h_units = b.ue() + 1, b.ue() + 1
    frame_mbs_only = b.u(1)
    if not frame_mbs_only:
        b.u(1)
    b.u(1)                                     # direct_8x8_inference
    crop = [0, 0, 0, 0]
    if b.u(1):
        crop = [b.ue() for _ in range(4)]
    cx = 2 if chroma in (1, 2) else 1
    cy = (2 if chroma == 1 else 1) * (2 - frame_mbs_only)
    width = w_mbs * 16 - cx * (crop[0] + crop[1])
    height = (2 - frame_mbs_only) * h_units * 16 - cy * (crop[2] + crop[3])
    return profile, width, height


def parse_sdp(sdp):
    info = {"rtpmap": re.findall(r"a=rtpmap:([^\r\n]+)", sdp)}
    m = re.search(r"sprop-parameter-sets=([^,;\s]+)", sdp)
    if m:
        try:
            info["profile"], info["width"], info["height"] = sps_resolution(m.group(1))
        except (IndexError, ValueError):
            pass
    return info


# -- high-level operations -------------------------------------------------
def unauthenticated_status(host, port, path, timeout=5.0):
    c = RtspClient(host, port, path, user=None, timeout=timeout)
    try:
        status, _, _ = c.request("DESCRIBE", headers="Accept: application/sdp\r\n")
        return status
    finally:
        c.close()


def unauthenticated_setup_status(host, port, path, timeout=5.0):
    """SETUP the first track WITHOUT a prior DESCRIBE and without credentials.
    Stock LIVE555 2014 only authenticated DESCRIBE, so this returned 200 and
    the stream could be played without a password (BUG-013)."""
    c = RtspClient(host, port, path, user=None, timeout=timeout)
    try:
        status, _, _ = c.request("SETUP", f"rtsp://{host}:{port}/{path}/track1",
                                 "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\n")
        return status
    finally:
        c.close()


def setup_status(timeout=5.0, **conn):
    """Authenticated DESCRIBE + SETUP of every track; returns the RTSP status
    line of the SETUP (e.g. '... 453 Not Enough Bandwidth' when the server's
    client limit is reached). Tears the session down afterwards."""
    cfg = {**DEFAULTS, **conn}
    c = RtspClient(cfg["host"], cfg["port"], cfg["path"], cfg["user"], cfg["password"], timeout=timeout)
    try:
        c.describe()
        try:
            c.setup_all()
        except RtspError as e:
            return str(e)
        c.teardown()
        return "RTSP/1.0 200 OK"
    finally:
        c.close()


def probe(seconds=10.0, keepalive=None, teardown=True, **conn):
    """Full session: DESCRIBE/SETUP/PLAY, read media, then TEARDOWN (or drop
    the socket when teardown=False). Returns a report dict."""
    cfg = {**DEFAULTS, **conn}
    c = RtspClient(cfg["host"], cfg["port"], cfg["path"], cfg["user"], cfg["password"])
    try:
        sdp = c.describe()
        c.setup_all()
        c.play()
        elapsed, stats = c.read_rtp(seconds, keepalive)
        if teardown:
            c.teardown()
    finally:
        c.close()
    report = {"sdp": parse_sdp(sdp), "elapsed": elapsed}
    for st in stats.values():
        report["video" if st["pt"] == 96 else "audio"] = st
    return report


def _print_report(r):
    sdp = r["sdp"]
    print(f"SDP rtpmap: {sdp['rtpmap']}")
    if "width" in sdp:
        print(f"SPS: profile {sdp['profile']}, {sdp['width']}x{sdp['height']}")
    for kind in ("video", "audio"):
        st = r.get(kind)
        if not st:
            print(f"{kind}: no packets")
            continue
        extra = f" fps={st['fps']:.1f}" if kind == "video" else ""
        print(f"{kind}: pt={st['pt']} packets={st['packets']} kbps={st['kbps']:.0f}{extra} "
              f"rtp_span={st['rtp_span']:.2f}s/{r['elapsed']:.1f}s lost={st['lost']}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default=DEFAULTS["host"])
    ap.add_argument("--port", type=int, default=DEFAULTS["port"])
    ap.add_argument("--path", default=DEFAULTS["path"])
    ap.add_argument("--user", default=DEFAULTS["user"])
    ap.add_argument("--password", default=DEFAULTS["password"])
    ap.add_argument("--seconds", type=float, default=10.0, help="media read time")
    ap.add_argument("--keepalive", type=float, help="send GET_PARAMETER every N seconds")
    ap.add_argument("--abandon", action="store_true",
                    help="PLAY for 2 s, then drop the socket without TEARDOWN")
    a = ap.parse_args()
    conn = dict(host=a.host, port=a.port, path=a.path, user=a.user, password=a.password)

    print(f"unauthenticated DESCRIBE: {unauthenticated_status(a.host, a.port, a.path)}")
    if a.abandon:
        probe(seconds=2, teardown=False, **conn)
        print("session abandoned without TEARDOWN; the server should reclaim it in ~65 s")
        return 0
    report = probe(seconds=a.seconds, keepalive=a.keepalive, **conn)
    _print_report(report)
    video = report.get("video")
    return 0 if video and video["fps"] > 0 and video["lost"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
