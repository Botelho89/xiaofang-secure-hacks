# Project Status: Where We Stopped

> **Read this first when resuming work.** It holds the current focus and the next steps. Every open item is in [BACKLOG.md](BACKLOG.md), and the history of findings is in [JOURNAL.md](JOURNAL.md). Update this page at the end of every work session (see the session protocol in [`AGENTS.md`](../../AGENTS.md)).

**Last session:** 2026-12-18  
**Target device:** Xiaomi XiaoFang 1S (Sonix SN98600 / SC2135 / RTL8188EUS)

---

## Current focus

Make the project installable by other people with **factory-stock** cameras and ship ready-to-flash MicroSD images.

## Last session (2026-12-18)

* **32 kHz Anti-Aliased FIR Decimation & Pop Fix (`snx_rtsp_server_auth`, deployed live on `192.168.10.110`):** replaced the 4-tap boxcar with a 13-tap integer Q15 symmetric anti-aliasing FIR (`Decimator4xFIR` in [`audio_dsp.h`](../../src/snx_rtsp_server/include/audio_dsp.h): `1 kHz -0.57 dB`, `6 kHz -29.1 dB`, `8 kHz -44.7 dB`, `12 kHz -62.8 dB`), dialed `VocalPresenceEQ` `2100 Hz` boost from `+5.5 dB` to `+2.5 dB`, and lowered ALSA `period_size` from `4096` (`128 ms`) to `1024` (`32 ms`, keeping `buf=32768`). Quiet-window spikes dropped **`9 -> 0`**, `Noise floor` dropped **`-62.70 -> -72.25 dB`**, `RMS min` `-49.7 -> -52.9 dB`, `max_d2` `18504 -> 11824` (`mean_d1` `506.0 -> 415.2`), while keeping **`+14.9` to `+20.3 dB`** at `2.2–3.6 kHz` vs `16 kHz`. `0.000%` clip, **zero `-EPIPE`**, MD5 `1dcb5f01cd151da393b62ed9c2d4e6d5`, `make test` **6/6 PASSED**.
* **32 kHz Hardware ADC Oversampling (`87fa1a7`):** bumped ALSA capture to **`32000 Hz`** (`4:1` decimation, `PCMA/8000/1`), opening the full `2.2–4.0 kHz` consonant band (`+12.5` to `+27.7 dB` vs `16 kHz`). Initial 4-tap boxcar let ultrasonic aliasing fold back as faint pops (`9` quiet-window spikes), fixed by `Decimator4xFIR` above.
* **16 kHz Hardware ADC Oversampling (`4d1a3db`):** disassembly of `snx_aud_sigma.ko` (`sigma_delta_hw_params`) and live TV FFT uncovered a **~1.1 kHz brick-wall rolloff** in the Sonix Sigma-Delta ADC at `8 kHz` (`-93.5 dB` at `1.2–1.4 kHz`). Switching ALSA capture to **`16000 Hz` with 2:1 software decimation** doubled the usable vocal bandwidth (`1.2–1.4 kHz: +31.6 dB`), laying the groundwork for `32 kHz`.
* **Voice DSP Fine-Tuning (`8bdfafe`) & `SoftNoiseGate` (`affc3b5`):** added [`audio_dsp.h`](../../src/snx_rtsp_server/include/audio_dsp.h) (`SoftNoiseGate` `-12.1 dB` quiet-room RMS, `VocalPresenceEQ`, `soft_limit_pcm` smooth knee); `make test` **6/6 PASSED**.
* **ISP Exposure Controls (`a8575e7`, deployed live on `192.168.10.110`):** exposed working AE knobs `ISP_OUTDOOR_MODE` (default `0` = Indoor) and `ISP_FPS_CTRL` (default `1` = Dynamic FPS, `0` = Fixed FPS for sharper night motion). Disassembly of `snx_isp.ko` (`ae_min_fps_write_proc`) confirmed `/proc/isp/ae/min_fps` clamps input to `0..8` and stays at `7` on SC2135, so `min_fps` was dropped instead of shipping a dead knob. `3072 kbps` / `4096 kbps` H.264 bitrate options were already present.
* **Smart Auto Day/Night (`3e7470d`, deployed live on `192.168.10.110`):** replaced the binary-LDR-only switch with ISP AE `gain` + LDR hysteresis (`IR_NIGHT_GAIN=4500`, `IR_DAY_GAIN=3400`, 6 s debounce, 5-min anti-oscillation lockout on immediate bounce-back) calibrated from live room measurements (`light ON: gain=2896, fps=24, absy=27`; `light OFF: gain=6144, fps=10, absy=0`, both `LDR=0`). Verified live transitions (`20:11 → DAY`, `20:13 → NIGHT`, `20:40 → DAY`, zero oscillation).
* **Motion Detection Anti-False-Positive Filters (`d43316a`, deployed live on `192.168.10.110`):** added 3 zero-CPU filters in [`motion_math.h`](../../src/fang_hwmon/motion_math.h) / [`main.c`](../../src/fang_hwmon/main.c) (`50 KB` stripped ARMv5, `libc.so.0` only): temporal persistence (`MD_MIN_TICKS=2` consecutive 500 ms ticks), 4-connected 16×12 spatial cluster BFS (`MD_CLUSTER_ONLY=1`), and global light/cloud flash rejection (`MD_MAX_FLASH_PCT=75`). Verified `make test` **6/6 PASSED** (added `test_cluster_and_flash`), 100% MD5 parity, and live JSON/UI controls on `192.168.10.110` without overwriting `/etc/motion.conf`.
* **22-hour motion health audit (`192.168.10.110`):** `up 1 day, 20:16`, `fang-hwmon` `324 KB` RSS / `4` FDs, `snx_rtsp_server_auth` `1.8 MB` RSS / `8` FDs, `0` zombies, `27.2 MB` RAM available, `65/65` webhooks delivered (`HTTP 200`), zero IR-Cut false trigger on night transition (`17:15:00`), `/media/motion` capped at `50` JPEGs (`4.8 MB`) with `50`-line `events.idx`.
* **Earlier session (2026-12-17):** shipped HTTP Motion Webhook (`12b34c3`), Auto-Presence by Phone MAC (`96a08ac`), Home Assistant Media Gallery guide (`efb1886`, `04f7e25`, `7563cf7`), 15-min idle session timeout (`cf2e46b`), gallery speedup (`048bf71`), and `make hil_test` **53/53 (100.0%)**.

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
- [x] **Hardware Motion Detection & Auto-Presence:** SN98600 ISP channel 2 (`16×12` grid, 0% CPU) + zero-fork raw ARP/mDNS phone MAC presence (Home/Away + optional Privacy Mode + LAN scanner) in [`fang-hwmon`](../../src/fang_hwmon/main.c) and [`/cgi-bin/motion`](../../custom_os/rootfs_overlay/www/cgi-bin/motion).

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
