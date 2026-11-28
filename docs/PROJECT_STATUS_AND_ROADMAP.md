# Project Status, Verification Baseline & Future Roadmap

**Last updated:** 2026-11-28  
**Target device:** Xiaomi XiaoFang 1S (Sonix SN98600 / SC2135 / RTL8188EUS)  
**Git baseline:** `master` (ahead of `origin/master` by local verified commits; ready to push)

---

## 1. Current Operational Snapshot (2026-11-28)

### Live Camera State
* **Network endpoint:** `192.168.10.110` (MAC `34:CE:00:D5:71:D9`, SSID `Portal do Alem`)
* **Parity:** 100% MD5 parity verified between the live MicroSD rootfs (`/`) and `custom_os/rootfs_overlay/`, as well as `snx_autorun.sh` and `pivot_boot.sh` on boot partitions.
* **Memory & CPU baseline:** `MemTotal` ~36 MB (`36,956 KB`), ~27 MB available (free + buffers + cache), idle load average `~0.10`, `snx_rtsp_server_auth` `VmRSS ~1.7 MB` with `8` open FDs when idle.
* **Logging:** BusyBox `syslogd -C256 -m 0` (256 KB RAM ring buffer) owns `/dev/log` with `klogd` attached; `04-logrotate` caps `/tmp/*.log`, `/proc/1/root/var/log/*`, and `custom_boot.log` at 128 KB while pruning expired web sessions.

### Verification Results
* **Host Unit Tests (`make test`):** **3/3 PASSED** (`test_alaw` 65,536-input ITU-T verification, `test_dsp_filter` 4th-order Butterworth HPF, `test_h264_sps` SDP/SPS parsing).
* **HIL Qualification Suite (`make hil_test` against `192.168.10.110`):** **46/46 PASSED (100.0%)** in `161.46s` across all 7 tiers:
  * **Tier 1–3:** Unit checks, ARMv5 ELF ABI & `DT_NEEDED` audit, ICMP latency (`2.82 ms` avg), and port surface audit (only `22`, `80`, `554` open; `21`, `23`, `2323` closed).
  * **Tier 4:** RTSP Digest `401` challenge, `OPTIONS`, 1080p25 H.264 High Profile + G.711 A-law (`PCMA/8000/1`), `0` lost packets.
  * **Tier 5:** Web session auth, all 6 authenticated CGI pages, fuzzing resistance, unauthenticated `snapshot.cgi` `401` rejection, and authenticated JPEG `SOI`/`EOI` integrity.
  * **Tier 6:** MicroSD rootfs invariance (`mmcblk0p2` `ext2`), LDR sensor, IR-cut solenoid, `fang-led`, `03-button-daemon`, and ALSA card0 capture device.
  * **Tier 7:** 3 concurrent 1080p RTSP clients + 20 concurrent authenticated snapshots + 25 HTTP requests sustained without drops, `-188 KB` net RAM delta (`0` zombies), and 65s abandoned RTSP session reclamation (`fds 8 -> 12 (abandoned) -> 8`; encoder `active -> idle`).

---

## 2. Completed Milestones

- [x] **Brick-proof MicroSD pivot architecture:** SPI NOR (`mtd0`–`mtd5`) untouched with MD5-verified raw backups in `stock_firmware/backup_flash_mtd/`.
- [x] **Hardware H.264 1080p25 / GOP 25 RTSP server:** [`snx_rtsp_server_auth`](../src/snx_rtsp_server/main.cpp) with RFC 2617 Digest auth and 65s LIVE555 session reclamation.
- [x] **Zero-downtime hardware JPEG snapshots:** On-demand `/dev/video2` MJPEG capture triggered via `SIGUSR1` + atomic file rename without interrupting active RTSP clients.
- [x] **Calibrated audio & DSP pipeline:** Direct ALSA `hw:0,0` 16-bit `S16_LE` capture, 4th-order Butterworth HPF (`220 Hz`), `+6.8 dB` vocal clarity boost + soft limiter, `SCHED_FIFO` real-time thread, and ITU-T G.711 A-law encoding (`+30 dB` boost, `+24.0 dB` PGA, `Gain=18`, DC-comp ON).
- [x] **Centralized ISP & Night Vision control:** [`fang-isp-apply`](../custom_os/rootfs_overlay/usr/bin/fang-isp-apply) shared across [`fang-ir-control`](../custom_os/rootfs_overlay/usr/bin/fang-ir-control), [`21-ir-control`](../custom_os/rootfs_overlay/etc/scripts/21-ir-control), [`20-rtsp-server`](../custom_os/rootfs_overlay/etc/scripts/20-rtsp-server), and [`camera`](../custom_os/rootfs_overlay/www/cgi-bin/camera).
- [x] **Hardened Web Console:** SHA3-512 salted login, `HttpOnly; SameSite=Strict` cookies, CSRF tokens, brute-force lockout, safe CGI escaping/file writes, `System` diagnostics page, and session-authenticated `snapshot.cgi`.
- [x] **24/7 memory & log protection:** `256 KB` RAM ring-buffer `syslogd` owning `/dev/log` + `04-logrotate` daemon.
- [x] **Parameterized 7-tier HIL suite:** Environment-configurable IP/credentials, pure-Python `rtsp_probe.py` fallback, and night-mode AE framerate tolerance.

---

## 3. Pending Actions & Future Backlog

### Immediate / Operational
1. **Push commits to remote:** Run `git push origin master` when ready to publish the latest commits (`fix(web)`, `refactor(isp)`, `feat(logging)`, `test`, `docs`).
2. **Rotate default passwords on the camera:** Change `ismart12` for Web/SSH (`http://192.168.10.110/cgi-bin/security`) and RTSP (`http://192.168.10.110/cgi-bin/camera`) once field testing is complete.
3. **Multi-day soak observation:** Uptime on 2026-11-28 was `~22.5h` (consistent with an overnight power cycle rather than a software fault, since `snx_wdt` is unloaded and RAM/logs are clean). Re-check `uptime`, `free`, and `logread` after several continuous days on stable 5V power.

### Short-Term Engineering Improvements
1. **Optional token / HTTP Basic Auth on `snapshot.cgi`:** Currently `snapshot.cgi` requires the `fang_sid` session cookie. If Home Assistant `still_image_url` polling is desired without cookie auth, add optional HTTP Basic or pre-shared token support.
2. **Quiet `/tmp/rtsp.log` chatter (on next C++ rebuild):**
   - Suppress or rate-limit the per-second `Stats::notify` `fprintf` lines in [`V4l2DeviceSource.cpp`](../src/snx_rtsp_server/V4l2DeviceSource.cpp) and [`AlsaDeviceSource.cpp`](../src/snx_rtsp_server/AlsaDeviceSource.cpp) so `/tmp/rtsp.log` does not rotate every ~25 minutes during 24/7 NVR streaming.
   - Investigate `libsnx_rc.so`'s `Can find folder rc->rc_folder, default folder is /etc/rc` message when FPS changes.
3. **Clean up [`build.sh`](../src/snx_rtsp_server/build.sh):** Avoid modifying the shared toolchain's `bits/typesizes.h` in-place via `sed -i` and drop the legacy `-Wl,-rpath,/media/mmcblk0p2/data/usr/lib/rtsp_lib` linker flag.

### Long-Term / Nice-to-Have
1. **Unified C hardware supervisor daemon:** Replace the shell polling loops in `03-button-daemon` (`500 ms`) and `fang-ir-control` (`2 s`) with a single lightweight C daemon to eliminate ~2.5 `fork/exec` per second (~216k PIDs/day).
2. **DMA fragmentation monitoring:** Monitor `snx_vb2` contiguous DMA allocations (~3.1 MB per hardware snapshot) during multi-week uptime if frequent `snapshot.cgi` polling is enabled.

---

## 4. Quick Resume Commands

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
```
