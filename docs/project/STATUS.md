# Project Status: Where We Stopped

> **Read this first when resuming work.** It holds the current focus and the next steps. Every open item is in [BACKLOG.md](BACKLOG.md), and the history of findings is in [JOURNAL.md](JOURNAL.md). Update this page at the end of every work session (see the session protocol in [`AGENTS.md`](../../AGENTS.md)).

**Last session:** 2026-11-28  
**Target device:** Xiaomi XiaoFang 1S (Sonix SN98600 / SC2135 / RTL8188EUS)

---

## Current focus

Make the project installable by other people with **factory-stock** cameras, not only on the dev unit.

## Last session (2026-11-28)

* Usability review for new users. Added `backup_flash.sh`, `prepare_sdcard.sh --recovery`, the one-shot `wifi.txt`, and the docs split into `user/`, `technical/` and `project/`. Committed (`07c05e8`, `4f1397b`) and pushed.
* Found **BUG-001**: the dev unit's stock `/etc` carries fang-hacks patches, so factory-stock cameras are untested.
* TASK-002 done: the new `pivot_boot.sh` is deployed and verified on hardware.
* **Incident:** the remote `reboot -f` used for the deploy left the camera without Wi-Fi (`wlan0` missing) until the user power-cycled it. Post-mortem in the [journal](JOURNAL.md#2026-11-28-incident-remote-reboot-left-the-camera-offline-until-a-power-cycle). This led to **BUG-011**, ANL-006 and TASK-012, a mandatory **critical change protocol** in `AGENTS.md`, and the read-only `embedded-reviewer` agent.
* HIL after the incident: **44/46**. The two failures are a multi-client RTSP regression (**BUG-012**).
* Incident docs, reviewer agent and protocol committed (`6498ba9`) and pushed.
* **BUG-012 fixed** (2-client limit, 5 s snapshot limit, slow clients disconnected) and **BUG-013 fixed** (the stream was playable without a password). Reviewed by `embedded-reviewer` (NO-GO → fix → GO WITH CONDITIONS), deployed without a reboot, **HIL 48/48**, parity OK. Committed as `b8286fd` (BUG-013, security) and `388b7a2` (BUG-012, includes the rebuilt overlay binary) and pushed. TASK-003 closed.
* End of session: working tree clean, `master` = `origin/master`, the camera runs exactly what is committed. Nothing pending deploy.

## Next steps (in order)

1. **[TASK-014](BACKLOG.md#task-014):** play the stream with VLC, go2rtc, Home Assistant and Frigate. Confirm that each one authenticates SETUP/PLAY, that GET_PARAMETER keep-alives and TEARDOWN get 200, and that a 3rd client gets 453 without breaking the other two. No camera change needed (not critical).
2. **[BUG-011](BACKLOG.md#bug-011) + [TASK-012](BACKLOG.md#task-012):** boot diagnostics on FAT32, then Wi-Fi recovery in `01-network`. Both are critical changes: reviewer first, and reboot only with the user next to the camera.
3. **[TASK-001](BACKLOG.md#task-001):** run `prepare_sdcard.sh` (both modes) on a real card.
4. **[BUG-001](BACKLOG.md#bug-001) / [ANL-001](BACKLOG.md#anl-001):** get access to a factory-stock camera.
5. Lower priority: [BUG-014](BACKLOG.md#bug-014) (rejected SETUP leaves a 65 s session), [TASK-013](BACKLOG.md#task-013) (snapshot thread split).

## Blockers

* BUG-001 can only be validated on a factory-stock unit.
* **No remote reboots** of the dev unit until BUG-011 is fixed, unless the user is next to the camera (critical change protocol).

---

## State of the dev unit

### Dev unit
* **Network endpoint:** `192.168.10.110` (maintainer's development unit)
* **Stock side of the unit:** firmware `3.0.3.56` whose `/etc` (`mtd4`) was patched by an earlier fang-hacks install (`DISABLE_CLOUD=1`: no `iSC3S` cloud app, no `snx_wdt` watchdog). **Untouched factory firmware has not been validated yet** (see backlog).
* **Parity:** 100% MD5 parity verified between the live MicroSD rootfs (`/`) and `custom_os/rootfs_overlay/`, as well as `snx_autorun.sh` and `pivot_boot.sh` on boot partitions (re-verified for `pivot_boot.sh` on 2026-11-28 after TASK-002: `1e56dd1b…`).
* **Memory & CPU baseline:** `MemTotal` ~36 MB (`36,956 KB`), ~27 MB available (free + buffers + cache), idle load average `~0.10`, `snx_rtsp_server_auth` `VmRSS ~1.7 MB` with `8` open FDs when idle.
* **Logging:** BusyBox `syslogd -C256 -m 0` (256 KB RAM ring buffer) owns `/dev/log` with `klogd` attached; `04-logrotate` caps `/tmp/*.log`, `/proc/1/root/var/log/*`, and `custom_boot.log` at 128 KB while pruning expired web sessions.

### Verification baseline

**Latest run (2026-11-28, after the BUG-012/013 deploy): 48/48** in 151.6 s (adds the BUG-013 auth test and the client-limit test). Tier 7 now: 2 clients ~11 s each, client #3 refused with 453, 20/20 snapshots with 3 hardware captures in 15 s, net RAM delta 88 KB with 0 zombies, abandoned session reclaimed (`fds 7 -> 11 -> 7`). The tier details below are from the earlier 46/46 run; Tier 7 there used 3 clients and is superseded.

* **Host Unit Tests (`make test`):** **3/3 PASSED** (`test_alaw` 65,536-input ITU-T verification, `test_dsp_filter` 4th-order Butterworth HPF, `test_h264_sps` SDP/SPS parsing).
* **HIL Qualification Suite (`make hil_test` against `192.168.10.110`):** **46/46 PASSED (100.0%)** in `161.46s` across all 7 tiers:
  * **Tier 1–3:** Unit checks, ARMv5 ELF ABI & `DT_NEEDED` audit, ICMP latency (`2.82 ms` avg), and port surface audit (only `22`, `80`, `554` open; `21`, `23`, `2323` closed).
  * **Tier 4:** RTSP Digest `401` challenge, `OPTIONS`, 1080p25 H.264 High Profile + G.711 A-law (`PCMA/8000/1`), `0` lost packets.
  * **Tier 5:** Web session auth, all 6 authenticated CGI pages, fuzzing resistance, unauthenticated `snapshot.cgi` `401` rejection, and authenticated JPEG `SOI`/`EOI` integrity.
  * **Tier 6:** MicroSD rootfs invariance (`mmcblk0p2` `ext2`), LDR sensor, IR-cut solenoid, `fang-led`, `03-button-daemon`, and ALSA card0 capture device.
  * **Tier 7:** 3 concurrent 1080p RTSP clients + 20 concurrent authenticated snapshots + 25 HTTP requests sustained without drops, `-188 KB` net RAM delta (`0` zombies), and 65s abandoned RTSP session reclamation (`fds 8 -> 12 (abandoned) -> 8`; encoder `active -> idle`).

---

## What works today

- [x] **Brick-proof MicroSD pivot architecture:** this project never writes SPI NOR; `backup_flash.sh` takes MD5-verified read-only dumps.
- [x] **Hardware H.264 1080p25 / GOP 25 RTSP server:** [`snx_rtsp_server_auth`](../../src/snx_rtsp_server/main.cpp) with RFC 2617 Digest auth and 65s LIVE555 session reclamation.
- [x] **Zero-downtime hardware JPEG snapshots:** On-demand `/dev/video2` MJPEG capture triggered via `SIGUSR1` + atomic file rename without interrupting active RTSP clients.
- [x] **Calibrated audio & DSP pipeline:** Direct ALSA `hw:0,0` 16-bit `S16_LE` capture, 4th-order Butterworth HPF (`220 Hz`), `+6.8 dB` vocal clarity boost + soft limiter, `SCHED_FIFO` real-time thread, and ITU-T G.711 A-law encoding (`+30 dB` boost, `+24.0 dB` PGA, `Gain=18`, DC-comp ON).
- [x] **Centralized ISP & Night Vision control:** [`fang-isp-apply`](../../custom_os/rootfs_overlay/usr/bin/fang-isp-apply) shared across [`fang-ir-control`](../../custom_os/rootfs_overlay/usr/bin/fang-ir-control), [`21-ir-control`](../../custom_os/rootfs_overlay/etc/scripts/21-ir-control), [`20-rtsp-server`](../../custom_os/rootfs_overlay/etc/scripts/20-rtsp-server), and [`camera`](../../custom_os/rootfs_overlay/www/cgi-bin/camera).
- [x] **Hardened Web Console:** SHA3-512 salted login, `HttpOnly; SameSite=Strict` cookies, CSRF tokens, brute-force lockout, safe CGI escaping/file writes, `System` diagnostics page, and session-authenticated `snapshot.cgi`.
- [x] **24/7 memory & log protection:** `256 KB` RAM ring-buffer `syslogd` owning `/dev/log` + `04-logrotate` daemon.
- [x] **Parameterized 7-tier HIL suite:** Environment-configurable IP/credentials, pure-Python `rtsp_probe.py` fallback, and night-mode AE framerate tolerance.

---

## Quick resume commands

```bash
# 1. Host unit tests
make test

# 2. Full 7-tier HIL qualification suite (defaults to CAM_IP=192.168.10.110)
make hil_test
# Or override IP / credentials:
CAM_IP=192.168.10.110 make hil_test

# 3. Quick 5-second RTSP stream probe
python3 tests/rtsp_probe.py --host 192.168.10.110 --seconds 5

# 4. Camera runtime health snapshot via SSH
sshpass -p ismart12 ssh -o StrictHostKeyChecking=no root@192.168.10.110 \
  'uptime; free; df -h / /tmp; ps w | grep -E "snx_rtsp|fang-ir|syslogd|logrotate" | grep -v grep'

# 5. Read-only flash backup of any unit
./backup_flash.sh 192.168.10.110
```
