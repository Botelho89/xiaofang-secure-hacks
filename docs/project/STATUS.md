# Project Status: Where We Stopped

> **Read this first when resuming work.** It holds the current focus and the next steps. Every open item is in [BACKLOG.md](BACKLOG.md), and the history of findings is in [JOURNAL.md](JOURNAL.md). Update this page at the end of every work session (see the session protocol in [`AGENTS.md`](../../AGENTS.md)).

**Last session:** 2026-11-29  
**Target device:** Xiaomi XiaoFang 1S (Sonix SN98600 / SC2135 / RTL8188EUS)

---

## Current focus

Make the project installable by other people with **factory-stock** cameras, not only on the dev unit.

## Last session (2026-11-29)

* Closed **BUG-004**, **BUG-014**, and **BUG-002** in one RTSP rebuild (reviewed by `embedded-reviewer` -> `GO WITH CONDITIONS`, deployed to `192.168.10.110` with zero reboot and MD5 `a9707c91b9a152ef2d9a05f91f3f0d30`):
  * **BUG-004:** `src/snx_rtsp_server/build.sh` now uses a private `build/compat_inc/bits/typesizes.h` override (`-I`) instead of `sed -i` on the shared toolchain, and drops the legacy `-Wl,-rpath,/media/mmcblk0p2/data/usr/lib/rtsp_lib`.
  * **BUG-014:** `RTSPServer.cpp` now authenticates `SETUP` in `handleRequestBytes()` before `createNewClientSession()` and immediately deletes newly created sessions that fail without binding `fOurServerMediaSession`; `ClientLimitRTSPServer.cpp` logs client release cleanly. Verified live: 12-request unauthenticated `SETUP` burst returns `12/12` `401` with `fds 7 -> 7`, and an unauthenticated 3rd client gets `401` (while authenticated 3rd gets `453`).
  * **BUG-002:** `Stats::notify` in `V4l2DeviceSource.cpp` and `AlsaDeviceSource.cpp` rate-limited from 1 s to 60 s (cutting `/tmp/rtsp.log` writes 60×; full 3-minute HIL run produced 35 lines); HIL `_rtsp_server_state()` switched from log polling to `/proc/$P/fd` socket count.
  * **BUG-003 investigated:** `strings libsnx_rc.so` confirmed it looks for `/etc/rc/rc.ini` (which stock 3.0.3.56 does not ship either); marked cosmetic.
* `make test` passed (4/4 suites); `make hil_test` passed **52/52 (100.0%)** in `187.99 s`.
* **Earlier today (2026-11-29):** fixed GitHub `GH007` private-email push block (`76be4d6`), built and deployed **TASK-015** (MicroSD firmware update system with rollback: `5fafaf9`, `ea06fe5`, `26096ed`, HIL 51/51).
* **Earlier session (2026-11-28):** usability review (`07c05e8`, `4f1397b`), `BUG-001` found, `TASK-002` done, remote-reboot incident (`6498ba9` / `BUG-011`), `BUG-012` & `BUG-013` fixed and deployed (`b8286fd`, `388b7a2`).

## Next steps (in order)

1. **[BUG-011](BACKLOG.md#bug-011) + [TASK-012](BACKLOG.md#task-012) + [BUG-006](BACKLOG.md#bug-006):** boot diagnostics on FAT32, Wi-Fi recovery in `01-network`, and sensor auto-detect guard in `rcS`. Critical boot-chain changes: `embedded-reviewer` first, and reboot test **only when the user confirms they are next to the camera**.
2. **[TASK-014](BACKLOG.md#task-014):** play the stream with VLC, go2rtc, Home Assistant and Frigate. Confirm that each one authenticates SETUP/PLAY, that GET_PARAMETER keep-alives and TEARDOWN get 200, and that a 3rd client gets 453 without breaking the other two.
3. **[TASK-001](BACKLOG.md#task-001):** run `prepare_sdcard.sh` (both modes) on a real card.
4. **[BUG-001](BACKLOG.md#bug-001) / [ANL-001](BACKLOG.md#anl-001):** get access to a factory-stock camera.
5. Lower priority: [TASK-013](BACKLOG.md#task-013) (snapshot thread split), [TASK-006](BACKLOG.md#task-006) (DHCP hostname).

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

**Latest run (2026-11-29, after BUG-004/014/002 deploy): 52/52 (100.0%)** in `187.99 s` (adds Tier 4 BUG-014 12-request unauthenticated `SETUP` burst check and Tier 7 `401`-before-`453` ordering check). Tier 4: `12/12` unauthenticated `SETUP` returned `401` (`fds 7 -> 7`). Tier 7: 2 clients `11.7 s` each, authenticated client #3 refused with `453 Not Enough Bandwidth` while unauthenticated #3 received `401 Unauthorized`, `20/20` snapshots in `20.7 s` with 4 hardware captures, `25/25` HTTP status requests, net RAM delta `328 KB` with `0` zombies, abandoned session reclaimed (`fds 7 -> 11 -> 7`, encoder `active -> idle`). `/tmp/rtsp.log` logged only 35 lines across the entire 3-minute run.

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
