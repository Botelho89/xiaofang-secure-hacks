# Architecture & Design

> Technical overview for contributors. End users should start with the [Installation Guide](../user/INSTALL.md).
> Open bugs and pending work live in [project/BACKLOG.md](../project/BACKLOG.md); the history of findings in [project/JOURNAL.md](../project/JOURNAL.md).

---

## 1. Project Motivation & Architectural Rationale

The camera's factory firmware was engineered exclusively for mobile pairing with the closed-source **Mi Home** application, binding functionality to vendor cloud infrastructure.

This project **decouples the underlying hardware from proprietary cloud lock-in**, transforming a discarded consumer camera into a **standard-compliant (RFC 2326 RTSP), 100% local, resource-efficient, and secure IP camera**.

```mermaid
flowchart TD
    subgraph STOCK["STOCK VENDOR FIRMWARE (Xiaomi/Mi Home)"]
        A1["SC2135 Sensor + ECM Mic"] --> B1["Kernel + Vendor Daemons<br>(iSC3S, miio_client, test_UP)"]
        B1 --> C1["Remote Cloud Brokers (AWS/China)<br>Proprietary TUTK P2P Relay"]
        C1 --> D1["Closed Mi Home App<br>(High Latency, Subscription Lock-In, EOL Risk)"]
    end

    subgraph CUSTOM["XIAOFANG SECURE OS (100% Local & Hardened)"]
        A2["SC2135 Sensor + ECM Mic"] --> B2["Hardware ISP/VC + ALSA DSP Filter<br>(4th-order Butterworth HPF)"]
        B2 --> C2["snx_rtsp_server_auth + Web Server<br>(Digest Auth & SHA3-512 Sessions)"]
        C2 --> D2["Local Subnet Infrastructure<br>(Home Assistant, Frigate, NVR, VLC, WebRTC)"]
    end
```

---

### 1.1 Flaws in Vendor Stock Firmware

1. **Vendor EOL & Cloud Deprecation:**
   * Consumer IoT hardware frequently suffers premature obsolescence when vendors drop support for legacy SKUs or decommission legacy authentication servers.
2. **Third-Party Telemetry & Privacy Exposure:**
   * All audio and video streams traverse external cloud relays via proprietary TUTK protocols (`libIOTCAPIs.so`, `libAVAPIs.so`). Payloads cannot be audited or verified by end-users.
3. **Incompatibility with Open NVR Standards:**
   * Factory builds lack standard **RTSP (Real-Time Streaming Protocol)** and **ONVIF** interfaces, blocking direct integration with **Home Assistant**, **Frigate NVR**, **Shinobi**, or on-premise NVRs.
4. **Severe Hardware Memory & CPU Saturation:**
   * The Sonix SN98600 SoC integrates **64 MB of DDR RAM** (of which 22 MB is carved out for the hardware ISP and VC engines, leaving `MemTotal` ~36 MB allocatable by Linux after kernel static reservations).
   * Factory builds spawn memory-heavy background daemons (`iSC3S`, `miio_client`, `test_UP`), exhausting available memory, forcing page churn, and elevating ARM9 core temperatures.
5. **High Latency & WAN Failure Sensitivity:**
   * Viewing camera video from the same room still negotiates sessions through remote cloud relays. WAN outages cut off access entirely.
6. **Known Security Vulnerabilities:**
   * Unauthenticated Telnet and FTP servers remain exposed on the local network by default.

---

### 1.2 The Decoupled Architecture: 100% Local & Autonomous

* **Absolute Data Sovereignty (Zero Cloud / Zero Telemetry):** No packets leave the local subnet. All vendor cloud binaries are disabled at boot.
* **Open Standard RTSP:** RFC 2326 compliant RTSP streaming server delivering 1080p25 H.264 video and 8 kHz G.711 A-law audio on standard port `554`.
* **Security Hardening:** Digest authentication for RTSP streaming (`-A user:pass`), web management interface with SHA3-512 salted hashes, CSRF validation, and brute-force protection.
* **Low Resource Footprint:** Idle CPU usage drops to ~5–10% with > 25 MB free RAM, keeping the SoC cool for continuous 24/7 recording.
* **Complete Hardware Control:** Real-time ISP tuning (LDR-triggered night vision, image rotation, 3D noise reduction, dynamic range compression, and calibrated microphone gain).

---

### 1.3 Architectural Comparison Matrix

| Criteria | Stock Firmware (Xiaomi) | Legacy Hacks (`fang-hacks`) | **XiaoFang Secure OS** |
| :--- | :--- | :--- | :--- |
| **Cloud Dependency** | Mandatory (Mi Cloud / External Servers) | Disabled via loop scripts | **Zero Cloud (100% autonomous and local)** |
| **Streaming Protocol** | Proprietary closed P2P | Unauthenticated RTSP | **RFC 2326 RTSP with Digest Authentication** |
| **NVR / Home Assistant** | Incompatible | Vulnerable unauthenticated feed | **Native, low-latency, and authenticated** |
| **Web Console Security** | None (unauthenticated Boa server) | Open without auth, shell injection | **SHA3-512 auth, CSRF tokens, brute-force defense** |
| **Microphone Capture** | Functional only in Mi Home app | Muted / zero gain / acoustic popping | **Calibrated (+30dB Boost, Butterworth HPF, zero pops)** |
| **Memory / CPU Overhead**| Severe (~100% RAM exhaustion) | Moderate (inefficient polling loops) | **Minimal (~5–10% CPU, >25 MB RAM free)** |
| **Remote WAN Access** | Via vendor cloud servers | Insecure router port forwarding | **Through your own VPN (WireGuard / Tailscale); no port forwarding** |
| **Brick Risk** | N/A (closed vendor image) | Moderate (scripts touching flash) | **Minimal: runs from MicroSD, never writes SPI NOR (the optional vendor downgrade is the only flash write)** |

---

## 2. Mandatory Firmware Prerequisite (≤ 3.0.3.56) & Recovery

> [!IMPORTANT]
> **Compatibility Prerequisite:** For the non-invasive MicroSD pivot bootloader to function, the internal SPI NOR firmware must be **version 3.0.3.56 or lower** (e.g., `3.0.3.56`).

### Why is this version required?
Subsequent vendor releases (such as 3.3.x+) intentionally patched out the automatic hotplug script execution vector (`snx_autorun.sh`). In build **3.0.3.56**, this vector remains operational, enabling a clean root transition (`pivot_root` / `chroot`) to the MicroSD card without requiring serial UART soldering, EEPROM programmers, or flash modification.

### How to recover/downgrade from newer firmware:
You don't need to know your version in advance. If the camera ignores the provisioned card (no `custom_boot.log` appears on its FAT32 partition), downgrade to **3.0.3.56**:

1. Prepare a downgrade card: `sudo ./prepare_sdcard.sh --recovery /dev/sdX`. This creates a FAT32 card with [`FIRMWARE_660R.bin`](../../stock_firmware/downgrade_recovery/FIRMWARE_660R.bin), MD5 `12c424a07178dceedb4b05130f736757`. Alternatively, copy that file to the root of any FAT32 card.
2. Power down the camera. Insert the card.
3. Depress and hold the **Setup/Reset** button on the base with a paperclip.
4. Connect 5V USB power while maintaining button pressure for **15 seconds** until the rear status LED turns solid yellow/orange.
5. Release the button and wait approximately 2 minutes. The camera flashes the image, blinks, and reboots into build 3.0.3.56.
6. Provision the card again with `sudo ./prepare_sdcard.sh /dev/sdX`.

This uses the bootloader's own recovery routine and is the only step in the whole procedure that writes the internal flash.

See **[`docs/GETTING_STARTED_FROM_SCRATCH.md`](../user/INSTALL.md)** for exhaustive step-by-step instructions.

---

## 3. Repository Layout

```text
xiaofang-secure-hacks/
│
├── prepare_sdcard.sh                     # MicroSD provisioner (install, or --recovery downgrade card)
├── backup_flash.sh                       # Read-only, MD5-verified SPI NOR backup over SSH
├── Makefile                              # Build orchestration (only needed to modify the C/C++ code)
│
├── custom_os/                            # XiaoFang Secure OS standalone distribution
│   ├── boot/                             # Bootloader trigger scripts (pivot_boot.sh, snx_autorun.sh)
│   ├── buildroot_configs/                # Buildroot defconfig for ARM926EJ-S
│   ├── rootfs_overlay/                   # POSIX rootfs tree (bin, sbin, etc, usr, www)
│   └── scripts/                          # Automation and toolchain setup scripts
│
├── src/                                  # Compilable C/C++ source code
│   ├── Makefile                          # Source subsystem build orchestrator
│   ├── snx_rtsp_server/                  # Live555-based RTSP streaming server with Digest Auth
│   │   ├── main.cpp                      # Server entry point and CLI option parser
│   │   ├── sn98600_record_audio.cpp      # ALSA capture and 4th-order Butterworth acoustic filter
│   │   ├── build.sh / Makefile           # Isolated out-of-source compilation in build/
│   │   └── include/                      # Cleaned Sonix SN98600 hardware headers
│   ├── snx_snapshot/                     # Standalone on-demand snapshot capture utility
│   └── audio_diag/                       # ALSA audio diagnostic and mixer tuning utility
│
├── tests/                                # Unit test suite for critical DSP and protocol modules
│   ├── test_alaw.cpp                     # ITU-T G.711 A-law encoding validation
│   ├── test_dsp_filter.cpp               # 4th-order Butterworth acoustic filter validation
│   ├── test_h264_sps.cpp                 # H.264 SPS parsing and SDP parameterization check
│   ├── hil_test_suite.py                 # Hardware-in-the-loop qualification suite (make hil_test)
│   ├── rtsp_probe.py                     # Dependency-free RTSP client used when ffmpeg is absent
│   └── Makefile                          # Unit test build and execution target
│
├── stock_firmware/                       # Untouched vendor factory artifacts
│   ├── backup_flash_mtd/                 # Where backup_flash.sh stores your dumps (git-ignored)
│   ├── downgrade_recovery/               # FIRMWARE_660R.bin (recovery downgrade image ≤ 3.0.3.56)
│   ├── extracted_etc/                    # Unpacked stock /etc partition assets
│   ├── hardware_binaries/                # Sonix platform utilities (gpio, audio)
│   └── kernel_modules/                   # Hardware kernel drivers (.ko)
│
├── homeassistant/                        # Pre-configured Home Assistant integrations (go2rtc, generic camera)
├── docs/
│   ├── README.md                         # Documentation index (by audience)
│   ├── user/INSTALL.md                   # Step-by-step installation for end users
│   ├── technical/                        # Architecture, boot internals, hardware/audio/image studies
│   └── project/                          # STATUS (where we stopped), BACKLOG (open items), JOURNAL (findings)
└── README.md                             # Primary repository overview and developer guide
```

---

## 4. Hardware Specifications

| Subsystem | Hardware Specification | Embedded Engineering Details |
| :--- | :--- | :--- |
| **Main SoC** | **Sonix SN98600** (ARM926EJ-S @ ~402 MHz) | ARMv5TEJ architecture, 16 KB I-Cache, 16 KB D-Cache, Little-Endian. |
| **System RAM** | **64 MB DDR** (in-package integration) | Statically partitioned: 10 MB (ISP), 12 MB (VC), `MemTotal` ~36 MB usable by Linux. |
| **Image Sensor** | **SmartSens SC2135** (CMOS 1/2.7") | 1080p Full HD (1920x1080), electronic rolling shutter, $2.8\mu\text{m}$ pitch. |
| **Onboard Flash**| **16 MB SPI NOR Flash** (`0x01000000` bytes) | Partitioned into 6 MTD blocks (`mtd0` through `mtd5`). |
| **WLAN Module** | **Realtek RTL8188EUS** (802.11b/g/n) | USB 2.0 internal bus interface, integrated PCB trace antenna. |
| **Audio I/O** | On-chip Sigma-Delta ADC + R2R DAC | Front electret condenser microphone (ECM) + 8-ohm 1W speaker. |
| **Night Vision** | **IR-Cut Mechanical Solenoid** + 850 nm LEDs | Bi-stable solenoid actuator driven via GPIO; LDR photodiode sensor. |
| **Storage Slot** | **MicroSD Card** (TF Card) | SDHC host interface (validated with 8 GB to 64 GB media). |

---

## 5. Memory Map & Brick-Proof Safety Design

The 16 MB SPI NOR flash layout:

```text
+-------------------------------------------------------------------------------------------------------+
|                                    SPI NOR FLASH 16 MB (0x01000000)                                   |
+--------------+---------------+----------------+----------------+----------------+---------------------+
| mtd0 (768 KB)| mtd1 (3.0 MB) | mtd2 (7.0 MB)  | mtd3 (4.0 MB)  | mtd4 (1.0 MB)  | mtd5 (256 KB)       |
|    uboot     |    kernel     |     rootfs     |     rescue     |      etc       |     userconfig      |
|  0x00000000  |  0x000C0000   |   0x003C0000   |   0x00AC0000   |   0x00EC0000   |     0x00FC0000      |
|     Raw      | uImage (gzip) |  CramFS (RO)   | uImage+initramfs|  JFFS2 (RW)   |    Raw Binary       |
+--------------+---------------+----------------+----------------+----------------+---------------------+
```

### Safety Rules:
1. **`mtd0` (U-Boot) and `mtd3` (Rescue) are Untouched:**
   * U-Boot initializes hardware and includes the emergency fallback to `mtd3` upon depressing Setup at boot.
2. **Verified Flash Backups:**
   * [`backup_flash.sh`](../../backup_flash.sh) dumps every partition read-only over SSH and verifies each copy against an MD5 computed on the camera. Dumps are per-camera (`mtd5` holds the unit's MAC and calibration) and are git-ignored. See [`stock_firmware/backup_flash_mtd/`](../../stock_firmware/backup_flash_mtd/).
3. **Isolated Test Execution on MicroSD:**
   * Development and runtime operations run entirely from MicroSD Partition 2 (`ext2`), mounted as root (`/`). This project never writes the SPI flash. The stock firmware, which still boots first, keeps maintaining its own JFFS2 `/etc` (`mtd4`).

---

## 6. Hardware Subsystems & Signal Calibration

### 6.1 Video Pipeline (Hardware-Accelerated H.264 1080p25)
* Video streaming utilizes Sonix hardware modules: `snx_isp.ko` (Image Signal Processor) and `snx_vc.ko` (Video Codec).
* Frames from the SC2135 sensor are encoded directly by hardware into H.264 (AVC High Profile) at 1920x1080 @ 25 FPS (GOP 25, one I-frame per second) with rate-controlled bitrates between 1500 and 2048 kbps.
* Encoded NAL units are ingested from `/dev/video1` without CPU software encoding overhead.

#### Streaming capacity and limits (BUG-012)
Measured on the dev unit (2026-11-28):

* The camera's TCP uplink over Wi-Fi is about **7.5 Mbit/s** (RTL8188EUS, MCS4, 20 MHz).
* One 1080p client needs about 2.1 Mbit/s. Three clients saturate the CPU (0 % idle) and nearly all of the uplink.

What the server does about it:

* **Client limit:** `snx_rtsp_server_auth -C N` (default **2**) refuses extra clients at SETUP with `453 Not Enough Bandwidth`. A slot counts from the first successful SETUP until the client's RTSP connection closes. It does not wait for the 65 s session reclamation, so a reconnecting NVR gets its slot back right away. See [`ClientLimitRTSPServer`](../../src/snx_rtsp_server/ClientLimitRTSPServer.cpp).
* **Slow clients are disconnected, not abandoned:** when a client's TCP send buffer stays full past LIVE555's 500 ms blocking send, the patched `RTPInterface` shuts that socket down so the player sees a disconnect and can reconnect. Stock LIVE555 silently stopped sending RTP and left the connection open forever. The TCP send buffer is raised to 128 KB (capped by `net.core.wmem_max`) so one keyframe fits.
* **Snapshots:** each hardware JPEG capture runs in the H.264 read thread and freezes all streams twice for about 0.17 s. The server takes at most one capture every 5 s, and `snapshot.cgi` serves the current picture in between.
* **Recommended deployment:** a single restreaming consumer (go2rtc / Frigate) between the camera and all viewers.

The vendored LIVE555 changes are marked `XIAOFANG PATCH` in `src/snx_rtsp_server/live/liveMedia/`.

### 6.2 Audio Subsystem (Sigma-Delta ADC & DSP Acoustic Filter)
Analog signals from the microphone are digitized by the integrated Sigma-Delta ADC (`snx_aud_sigma.ko`).

Factory configurations defaulted to muted gain stages, resulting in inaudible audio (`-45.7 dB`). We overhauled the audio pipeline in `sn98600_record_audio.cpp`:

```text
[Electret Capsule] 
       │
       ▼
 [SIG Capture Boost: +30 dB] ──► [SIG Capture PGA: +24.0 dB] ──► [PCM Ch0 Gain: 18]
                                                                        │
                                                                        ▼
                                                   [4th-Order Butterworth HPF @ 220 Hz]
                                                   (Eliminates 50/60 Hz Hum: -48 dB)
                                                                        │
                                                                        ▼
                                                   [Vocal Clarity Boost: +6.8 dB]
                                                   (Soft Limiter to ±32700)
                                                                        │
                                                                        ▼
                                                   [ITU-T G.711 A-law 64 kbps]
                                                   Stream Level: -23.6 dB (Clean & Crisp!)
```

* **Codec:** ITU-T G.711 A-law (PCM 8 kHz, 1 channel mono, 64 kbps).
* **CPU Consumption:** < 0.2% on ARM9.
* **Acoustic Improvements:** 50 Hz/60 Hz hum suppressed by **-48 dB**; vocal formants boosted by **+236%**; popping artifacts completely eliminated via `SCHED_FIFO` real-time scheduling.

### 6.3 Night Vision Subsystem (IR-Cut Solenoid & LDR Sensor)
* **Ambient Light Sensor (LDR):** Sampled via `gpio_aud read 2` (1 = Day, 0 = Night).
* **Mechanical IR-Cut Solenoid:** Driven via GPIO. Daylight engages the filter to preserve accurate color spectrum. Night retracts the filter and energizes 850 nm IR LEDs.
* **Autonomous Controller:** `/usr/bin/fang-ir-control` samples the LDR with 4-second hysteresis debouncing to prevent relay chatter from transient shadows or headlights.

---

## 7. Security Hardening vs. Legacy Hacks

Legacy community hacks (such as original `fang-hacks` from 2016) suffered from serious security vulnerabilities remediated in this project:

1. **Authenticated Web Management:**
   * Replaced unauthenticated CGI scripts with session-based authentication featuring **SHA3-512 with random salts**, `HttpOnly; SameSite=Strict` cookies, and **CSRF tokens** on all state-modifying POST requests.
2. **Brute-Force Rate Limiting:**
   * Client IP lockout enforced after 5 failed password attempts.
3. **Command Injection Elimination:**
   * Rewrote CGI backends with strict parameter type checking, completely eliminating `eval` usage.
4. **RTSP Digest Authentication:**
   * Replaced unauthenticated streams with [`snx_rtsp_server_auth`](../../src/snx_rtsp_server/main.cpp), enforcing RFC 2617 credentials (`-A user:pass`).
   * The vendored LIVE555 (2014.07.04) only checked credentials on DESCRIBE, so a client could skip it and SETUP/PLAY the stream without a password (BUG-013, found 2026-11-28). It is patched to authenticate SETUP and every in-session command (PLAY, PAUSE, TEARDOWN, GET/SET_PARAMETER). HIL Tier 4 checks that an unauthenticated SETUP gets `401`.
5. **Closing Insecure Ports:**
   * Unauthenticated Telnet (port 23) and anonymous FTP (port 21) are stopped and disabled in favor of encrypted SSH (`dropbear`, port 22).

---

## 8. MicroSD Firmware Update Pipeline

To update userland and boot scripts on an already provisioned MicroSD card without erasing user settings or touching SPI NOR (`/dev/mtd*`):

1. **Release packaging ([`scripts/build_release.sh`](../../scripts/build_release.sh), `make release`):**
   * Validates shell syntax (`sh -n`) and ARMv5 stripped ELF headers, stamps `rootfs/etc/os-release`, generates deterministic `SHA1SUMS` (BusyBox 1.22 provides `sha1sum`, not `sha256sum`) and `MANIFEST` (`FORMAT=1`, `VERSION`, `ARCH=armv5tejl`), and packs `build/releases/xiaofang-os-<version>.tar.gz` in `ustar` format.
   * Excludes all user configuration/secret files (`camera.conf`, `wpa_supplicant.conf`, `fang_web.conf`, `fang_hacks.cfg`, `hostapd.conf`, `hostname`, `TZ`, `resolv.conf`, `passwd`, `shadow`, `dropbear/*`) and static base libraries/modules.
2. **On-camera transactional installer ([`/usr/bin/fang-update`](../../custom_os/rootfs_overlay/usr/bin/fang-update)):**
   * Supports `verify`, `apply`, `rollback`, and `status` with a `/tmp/fang-update.lock` mutex and a 10 MB size cap.
   * Rejects non-regular/non-directory tar entries (`tar -tvzf` type check + `" -> "` hardlink check), path traversals (`..`, leading `/`, `*//*`, whitespace), protected/pseudo-FS paths (`is_protected_path` run both pre- and post-extraction), incomplete `SHA1SUMS` sets, and `sh -n` failures.
   * Backs up overwritten targets and records new files under `/var/updates/backup/prev/` before atomically installing `.new` -> MD5 check -> `mv -f`. Restarts only affected userland services via `nohup` without rebooting (never touching `01-network`, `11-dropbear`, or `httpd`).
3. **Web Console & CLI deployment ([`/www/cgi-bin/update`](../../custom_os/rootfs_overlay/www/cgi-bin/update), [`scripts/deploy_update.sh`](../../scripts/deploy_update.sh)):**
   * `/cgi-bin/update` bypasses `func.cgi`'s `parse_params`, enforces session cookie + query-string CSRF + 8-digit `Content-Length` bounds, streams raw binary `POST` bodies directly to disk, and returns JSON consumed by the **Firmware Update (MicroSD)** card in `/cgi-bin/system`.
