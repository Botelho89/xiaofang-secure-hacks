# Project Status: Where We Stopped

> **Read this first when resuming work.** It holds the current focus and the next steps. Every open item is in [BACKLOG.md](BACKLOG.md), and the history of findings is in [JOURNAL.md](JOURNAL.md). Update this page at the end of every work session (see the session protocol in [`AGENTS.md`](../../AGENTS.md)).

**Last session:** 2026-12-16  
**Target device:** Xiaomi XiaoFang 1S (Sonix SN98600 / SC2135 / RTL8188EUS)

---

## Current focus

Make the project installable by other people with **factory-stock** cameras and ship ready-to-flash MicroSD images.

## Last session (2026-12-16)

* Verified 4.5-day soak health on `192.168.10.110` (`up 4 days, 11:53`, load `0.16`, `0` zombies, `crash_log=none`, same `rtsp=1006` and `hwmon=21746` PIDs, only `72 KB` RAM delta, live local-time OSD `Sala  2026-12-16 18:24:56 BRT`).
* **TASK-007 (closed, `e9305e3`):** built rootless MicroSD image generator [`scripts/build_sdcard_image.sh`](../../scripts/build_sdcard_image.sh) + `make sdcard_image` (and `--recovery` mode), [`tests/test_sdcard_image.sh`](../../tests/test_sdcard_image.sh) (`make test` **5/5**), and updated [`docs/user/INSTALL.md`](../user/INSTALL.md).
* **TASK-013 (closed — measured):** `ffprobe` over 12 s with 2 forced hardware snapshots showed `25.9 fps` avg and max inter-frame gap of only `116.2 ms` (~3 frames); moving snapshots to a separate thread is unnecessary.
* **Hardware Motion Detection (new, deployed live on `192.168.10.110`):** integrated SN98600 ISP channel 2 (`16×12` grid, 0% CPU even with RTSP idle) into [`fang-hwmon`](../../src/fang_hwmon/main.c) with [`motion_math.h`](../../src/fang_hwmon/motion_math.h), IR-Cut 6 s false-alarm suppression, non-blocking JPEG capture to `/media/motion/` with circular pruning, and [`/cgi-bin/motion`](../../custom_os/rootfs_overlay/www/cgi-bin/motion) (live 1 Hz heatmap, interactive click/drag 16×12 zone mask editor, gallery + lightbox, CSRF + path-traversal protection). Host tests **6/6 PASSED** (`test_motion_math` added); live end-to-end trigger & 110 KB JPEG capture verified.
* **TASK-001 (closed, `2556fe1`):** validated `prepare_sdcard.sh` on a real 8 GB MicroSD (`/dev/sdd`): `--recovery` (`FANG_RECOV`), normal install (`FANG_BOOT` 256M FAT32 + `FANG_ROOTFS` 7G ext2, `root:root` & exec bits verified via `udisksctl`), and LUKS+LVM host-disk guard (`BUG-008` blocked `/dev/sda` immediately). Added `udevadm settle` + pre-`mkfs` unmount and expanded `--help` in `prepare_sdcard.sh` and `scripts/build_sdcard_image.sh`.
* **TASK-014 (progress) & TASK-010 (checked):** verified GStreamer `rtspsrc` (TCP + UDP, H.264 + PCMA) Digest auth + clean `TEARDOWN`; checked `/proc/buddyinfo` after 4.5 days uptime (`2`× 2 MB + `5`× 512 KB contiguous blocks free, healthy).
* **Earlier session (2026-12-12):** closed **BUG-016 + OSD v2** (`f04a996`, `9a4b341`), **TASK-009** (`56dab75` `fang-hwmon`), **TASK-008** (`de3aec6` Snapshot API Token), **BUG-011 & ANL-006** (`9ddad45`), **BUG-015** (`36754c0`), and **TASK-012 / BUG-006 / TASK-006 / TASK-005** (`17d81ef`).

## Next steps (in order)

1. **[TASK-014](BACKLOG.md#task-014):** test in-session RTSP auth with external clients (VLC, go2rtc, Home Assistant, Frigate).
2. **[BUG-001](BACKLOG.md#bug-001) / [ANL-001](BACKLOG.md#anl-001):** validate on a factory-stock 3.0.3.56 camera.
3. **[TASK-004](BACKLOG.md#task-004):** rotate default passwords (`ismart12`) on the dev unit when field testing is over.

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

**Latest run (2026-12-12, after TASK-008 deploy): 53/53 (100.0%)** in `144.32 s` (adds Tier 5 `Snapshot CGI API Token Auth Lifecycle`). Tier 4: `12/12` unauthenticated `SETUP` returned `401` (`fds 8 -> 8`). Tier 5: unauthenticated snapshot `401`, invalid token `401`, generated token cookie-less JPEG `200`, disabled token `401`. Tier 7: 2 clients `10.9 s` each, authenticated #3 refused `453` while unauthenticated #3 received `401`, `20/20` snapshots in `14.0 s` with 3 hardware captures, `25/25` HTTP status requests, net RAM delta `60 KB` with `0` zombies, abandoned session reclaimed (`fds 8 -> 12 -> 8`, encoder `active -> idle`).

* **Host Unit Tests (`make test`):** **4/4 suites PASSED** (`test_alaw`, `test_dsp_filter`, `test_h264_sps`, and `test_update.sh` 11/11 checks).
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
- [x] **MicroSD firmware update & rollback (`TASK-015`):** `make release`, `/usr/bin/fang-update`, `/cgi-bin/update` web upload, System UI card, and `scripts/deploy_update.sh`.
- [x] **Hardware Motion Detection & Snapshot Gallery:** SN98600 ISP channel 2 (`16×12` grid, 0% CPU) in [`fang-hwmon`](../../src/fang_hwmon/main.c) + [`/cgi-bin/motion`](../../custom_os/rootfs_overlay/www/cgi-bin/motion) interactive zone mask editor, live heatmap, and circular MicroSD gallery (`/media/motion/`).

---

## Quick resume commands

```bash
# 1. Host unit tests (C++ DSP/protocol + update system)
make test

# 2. Build a MicroSD firmware release package
make release

# 3. Deploy a release package over SSH
./scripts/deploy_update.sh build/releases/xiaofang-os-*.tar.gz 192.168.10.110

# 4. Full 7-tier HIL qualification suite (defaults to CAM_IP=192.168.10.110)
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
