# Reverse Engineering & Architecture of Xiaomi XiaoFang Firmware (Sonix SN98600)

This document provides a comprehensive technical breakdown of the embedded operating system on the **Xiaomi XiaoFang 1080p (iSmartCam)**, extracted via real-time inspection of MTD block devices and physical hardware memory. It establishes the architectural strategy for deploying a **lean, independent, production-grade Linux firmware** without brick risk.

---

## 0. Architectural Rationale & Critical Critique of Vendor Stack

The primary objective of this project is liberating hardware from vendor lock-in (Mi Home / Mi Cloud). Below is an embedded systems analysis of why the stock vendor firmware is problematic and how our decoupled architecture resolves it.

### 0.1 Flaws in the Stock Architecture

1. **Vendor Dependency & Cloud Obsolescence:**
   * Low-cost consumer IoT cameras rely entirely on vendor cloud endpoints. When the vendor discontinues support for an older SKU (End-of-Life) or mutates proprietary RPC schemas, functional hardware becomes unserviceable e-waste.
2. **Telemetry & Privacy Concerns:**
   * In the stock model, video and audio streams are encapsulated by closed-source TUTK libraries (`libIOTCAPIs.so`, `libAVAPIs.so`) and routed through foreign relay nodes to establish NAT traversal (proprietary STUN/TURN). Users cannot audit or verify packet payloads.
3. **Incompatibility with Open NVR Standards:**
   * Vendor firmware omits industry standards: **RFC 2326 RTSP** and **ONVIF**. Direct integration into **Home Assistant**, local **NVR** appliances, or computer vision engines (**Frigate NVR** with Coral TPU acceleration) is blocked by design.
4. **Severe Hardware Resource Saturation:**
   * The Sonix SN98600 SoC contains **64 MB DDR SDRAM**, of which 22 MB are carved out by kernel bootargs for the hardware ISP and H.264 video codec engines, leaving **~36 MB** (`MemTotal`) for kernel structures and userland after kernel static reservations.
   * Vendor firmware executes memory-heavy background daemons:
     * `/usr/bin/iSC3S/iSC3S`: Monolithic cloud process (~18 MB virtual memory).
     * `miio_client`: Xiaomi telemetry and message broker client.
     * `test_UP`: Maintenance upload daemon.
     * Continuous poll threads and shell watchdog loops.
   * This overhead starves memory, forces the kernel into aggressive page reclaiming, drops disk buffers, and keeps the ARM9 CPU (@ ~402 MHz) hot, accelerating board degradation.
5. **High Latency & Inoperability without WAN Uplink:**
   * Even when client and camera reside on the same LAN subnet, session negotiation often routes through remote cloud brokers. A WAN outage renders the device inaccessible locally.

### 0.2 Core Pillars of the Custom Architecture

* **100% Local Autonomy (Zero Cloud):** All telemetry, proprietary daemons, and external network calls are terminated. Network traffic is confined strictly to the LAN.
* **Standard-Compliant Interoperability:** H.264 video + G.711 A-law audio streamed over RFC 2326 RTSP (port 554), enabling native compatibility with Home Assistant, Frigate, go2rtc, Scrypted, Shinobi, Blue Iris, and VLC.
* **Hardened Security Baseline:** Digest authentication on RTSP streaming endpoints (`-A user:pass`), web console protected by salted SHA3-512 hashes, CSRF validation tokens, and rate-limited brute-force mitigation.
* **Resource Optimization:** Terminating cloud bloat drops idle CPU consumption to ~5–10% and leaves > 25 MB RAM free, keeping the device cool for 24/7 continuous recording.
* **Hardware Anti-Brick Invariance:** Low-level partitions (`mtd0` U-Boot and `mtd3` Rescue) remain untouched, preserving physical unbrick mechanisms via the hardware Setup button and MicroSD card.

---

## 1. SPI NOR Flash Memory Map (16 MB)

The XiaoFang camera utilizes a **16 MB** (`0x01000000` bytes) SPI NOR flash memory. The active MTD partition layout extracted from U-Boot and the Linux kernel:

```
+-------------------------------------------------------------------------------------------------------+
|                                    SPI NOR FLASH 16 MB (0x01000000)                                   |
+--------------+---------------+----------------+----------------+----------------+---------------------+
| mtd0 (768 KB)| mtd1 (3.0 MB) | mtd2 (7.0 MB)  | mtd3 (4.0 MB)  | mtd4 (1.0 MB)  | mtd5 (256 KB)       |
|    uboot     |    kernel     |     rootfs     |     rescue     |      etc       |     userconfig      |
|  0x00000000  |  0x000C0000   |   0x003C0000   |   0x00AC0000   |   0x00EC0000   |     0x00FC0000      |
|     Raw      | uImage (gzip) |  CramFS (RO)   | uImage+initramfs|  JFFS2 (RW)   |    Raw Binary       |
+--------------+---------------+----------------+----------------+----------------+---------------------+
```

### Partition Breakdown:

| Partition | Block Device | Capacity | Start Offset | End Offset | Filesystem / Type | Technical Role |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`mtd0`** | `/dev/mtd0` | 768 KB (`0xc0000`) | `0x00000000` | `0x000BFFFF` | Raw Bootloader | **U-Boot 2011.09 (Nov 24 2016)** with Sonix SPI/NAND driver support and environment variables. |
| **`mtd1`** | `/dev/mtd1` | 3.0 MB (`0x300000`) | `0x000C0000` | `0x003BFFFF` | `uImage` (Kernel) | **Linux Kernel 2.6.35.12** (gzip compressed). Contains platform drivers and Sonix BSP modules. |
| **`mtd2`** | `/dev/mtd2` | 7.0 MB (`0x700000`) | `0x003C0000` | `0x00ABFFFF` | **CramFS** (Read-Only) | Root filesystem (`/dev/root`). Hosts BusyBox v1.22.1, proprietary Sonix shared objects, and vendor daemons. |
| **`mtd3`** | `/dev/mtd3` | 4.0 MB (`0x400000`) | `0x00AC0000` | `0x00EBFFFF` | `uImage` + Initramfs | **Hardware Rescue Subsystem**. Standalone rescue kernel loaded by U-Boot when the Setup button is depressed at boot. |
| **`mtd4`** | `/dev/mtd4` | 1.0 MB (`0x100000`) | `0x00EC0000` | `0x00FBFFFF` | **JFFS2** (Read-Write) | Mounted at `/etc`. The only writable storage partition in the stock firmware. |
| **`mtd5`** | `/dev/mtd5` | 256 KB (`0x40000`) | `0x00FC0000` | `0x00FFFFFF` | Raw Binary | Factory calibration data: IEEE MAC address (`34CE00D571D9`), serial numbers, and cryptographic keys. |

---

## 2. DDR SDRAM Allocation (64 MB Total)

The **Sonix SN98600** processor (ARM926EJ-S @ ~402 MHz) contains **64 MB of integrated DDR memory**.

U-Boot statically reserves regions via kernel command-line parameters (`bootargs`):
```text
console=ttyS0,115200 root=/dev/mtdblock2 init=/linuxrc mem=64M isp=10M vc=12M vo=0M mtdparts=snx-spi:768k(uboot),3072k(kernel),7168k(rootfs),4096k(rescue),1024k(etc),256k(userconfig)
```

### Memory Reservation:
1. **`isp=10M` (10 MB):** Dedicated DMA buffer for the Image Signal Processor (ISP). Buffers raw Bayer frames from the SmartSens SC2135 sensor (demosaicing, 3A auto-exposure, OSD blending, NR3D, DRC).
2. **`vc=12M` (12 MB):** Dedicated DMA buffer for the Video Codec (VC) hardware accelerator (H.264 reference frame rings and entropy encoding).
3. **`vo=0M` (0 MB):** Video Output disabled (no display output).
4. **Kernel + Userland Usable Pool (`MemTotal`):** **~36 MB** (after kernel static reservations from the remaining 42 MB).

---

## 3. Component Architecture: Stock vs. XiaoFang Secure OS

```mermaid
flowchart TD
    subgraph FLASH["SPI NOR Flash (16 MB)"]
        uboot["mtd0: U-Boot 2011.09 (Stock)"]
        kernel["mtd1: Linux 2.6.35.12 (Stock)"]
        rootfs["mtd2: CramFS RO (Stock)"]
        rescue["mtd3: Rescue Kernel (Stock)"]
        etc["mtd4: JFFS2 RW (/etc) [CUSTOM TRIGGER]"]
        userconf["mtd5: Factory MAC & Keys (Stock)"]
    end

    subgraph SDCARD["MicroSD Card"]
        p1["Partition 1 FAT32 (FANG_BOOT)<br>• FIRMWARE_660R.bin<br>• snx_autorun.sh<br>• wifi.txt config"]
        p2["Partition 2 ext2 (FANG_ROOTFS)<br>• pivot_boot.sh<br>• RootFS Overlay<br>• snx_rtsp_server_auth<br>• Dropbear SSH"]
    end

    uboot --> kernel
    kernel --> rootfs
    kernel --> etc
    rootfs -->|mounts| etc
    etc -->|rc.local invokes| p1
    p1 -->|snx_autorun.sh pivots| p2
    p2 -->|launches| RTSP["RTSP Streaming Server (H.264/ALaw)"]
    p2 -->|launches| SSH["Dropbear SSH Server"]
    p2 -->|launches| HTTP["BusyBox HTTPD Web Console"]
```

### Comparative Analysis:

| Subsystem / Function | Stock Xiaomi Firmware | XiaoFang Secure OS |
| :--- | :--- | :--- |
| **Bootloader (`mtd0`)** | Proprietary Sonix U-Boot 2011.09. | **100% Stock** (untouched to ensure zero brick risk). |
| **Linux Kernel (`mtd1`)** | Linux 2.6.35.12 with Sonix BSP hardware drivers. | **100% Stock** (drives `snx_isp`, `sc2135`, `snx_vc`). |
| **Root Filesystem (`mtd2`)** | 7 MB CramFS with BusyBox and vendor daemons. | **100% Stock on flash**; vendor daemons neutralized at boot. |
| **Cloud Daemons** | `/usr/bin/iSC3S/iSC3S` (TUTK P2P telemetry broker). | **Not started** on the validated unit, whose stock `/etc` (`mtd4`) was patched by an earlier fang-hacks install (`DISABLE_CLOUD=1`). `00-stop-cloud` exists but `rcS` does not call it yet, so on untouched factory firmware the cloud app can still start (see Project Status backlog). |
| **Master Init (`/etc/init.d/rcS`)**| Initializes drivers and executes cloud client. | **Overlaid in chroot**: Loads drivers, configures ALSA, skips watchdog. |
| **Local Init (`/etc/init.d/rc.local`)** | Basic hostname configuration. | Unchanged by this project. On the validated unit, fang-hacks had added a call to `/etc/fang_hacks.sh`. The SD handoff itself comes from the stock hotplug hook below. |
| **Hotplug Vector** | `/etc/hotplug/sdcard` executing `snx_autorun.sh`. | **Utilized**: Executes Stage 1 bootloader handoff to MicroSD. |
| **Video Streaming** | Proprietary encrypted P2P stream to Mi Home app. | **RFC 2326 RTSP**: `snx_rtsp_server_auth` (Port 554) with Digest Auth. |
| **Remote Access** | Unauthenticated Telnet and FTP daemons. | **Dropbear SSH** (Port 22); Telnet and FTP disabled by default. |
| **Web Console (Port 80)** | None (or unauthenticated CGI scripts). | **Production Web Interface**: SHA3-512 session auth, CSRF, anti-bruteforce. |
| **IR-Cut / Night Vision** | Proprietary closed-source daemon. | **Optimized C/Shell Daemon**: `fang-ir-control` with hysteresis debouncing. |

---

## 4. Hardware Safety Net: Stock Rescue Mode

Reverse engineering of partition **`mtd3` (Rescue)** uncovered the factory recovery mechanism:
1. When the physical **Setup/Reset** button is held down during power-on for approximately 15 seconds:
   - U-Boot detects GPIO pull-down and redirects execution to `mtd3` (`0x00AC0000`).
2. The rescue kernel initializes an in-memory root filesystem (`initramfs`).
3. The rescue sequence scans the root of the MicroSD FAT32 partition for an image binary named:
   ```text
   FIRMWARE_660R.bin
   ```
4. This binary is a factory updater containing logic to reflash `mtd1` (kernel) and `mtd2` (rootfs), recovering the unit from software corruption.

> [!IMPORTANT]
> **Brick-Proof Guarantee:**
> As long as `mtd0` (U-Boot) and `mtd3` (Rescue) remain unmodified, the camera **cannot be hard-bricked**, since the physical Setup button remains capable of reflashing the firmware from a MicroSD card.

---

## 5. Build Platform Evaluation: Buildroot vs. Yocto Project

Evaluating **Yocto Project (Poky/OpenEmbedded)** against **Buildroot** for the resource-constrained Sonix SN98600 architecture:

| Engineering Parameter | Yocto Project (Poky) | Buildroot (Chosen Platform) | Verdict |
| :--- | :--- | :--- | :--- |
| **Target Architecture** | Modern multicore Cortex-A/x86 with gigabytes of RAM. | Constrained microprocessors (ARM926, MIPS), 16–64 MB RAM, 8–16 MB NOR. | **Buildroot is optimal**. Usable RAM (`MemTotal`) is ~36 MB. |
| **Idle RAM Footprint** | ~25 MB to 45 MB (SysVinit; systemd unviable). | **~4 MB to 6 MB** (BusyBox init + uClibc-ng). | **Buildroot**: Yocto triggers kernel OOM Killer during streaming. |
| **Rootfs Image Size** | Rarely under 20 MB without surgical recipe stripping. | **2.5 MB to 3.5 MB** compressed (CramFS/SquashFS). | **Buildroot**: Fits cleanly within 7 MB `mtd2` limit. |
| **BSP Layer Maintenance** | No upstream `meta-sonix`. Requires maintaining custom `.bb` recipes. | Highly modular; supports external toolchains, custom packages, and overlay trees. | **Buildroot**: Faster iteration with zero recipe overhead. |
| **Build Duration** | 1 to 3 hours; requires > 80 GB disk storage. | 5 to 15 minutes; requires < 5 GB disk storage. | **Buildroot**: Fast compile-test-deploy loop. |

---

## 6. Modern U-Boot and Kernel Feasibility (Linux 5.x / 6.x)

### Why NOT replace U-Boot (`mtd0`)?
1. **Critical Hard-Brick Risk:** A custom bootloader failure during DRAM initialization, clock PLL configuration, or pinmux setup results in a silent board without serial UART output. Recovery requires desoldering the SPI NOR chip or using a SOIC-8 test clip with a CH341A programmer.
2. **Absence of Upstream Mainline Code:** Sonix SN98600 support was never merged upstream. Available code is vendor U-Boot 2011.09 with Sonix patches.
3. **Requirement Met by Stock:** Stock U-Boot initializes in ~300 ms and incorporates the hardware rescue vector. Preserving `mtd0` guarantees long-term reliability.

### Why NOT migrate to Mainline Linux Kernel 5.x or 6.x?
1. **CPU Computation Bottleneck (ARM926EJ-S @ 402 MHz):**
   * The core lacks NEON SIMD instructions and hardware FPU (soft-float softfp ABI).
   * 1080p @ 30 FPS raw Bayer video generates ~60 MB/s of sensor bandwidth.
   * Software video encoding would lock the single CPU core at 100% at < 0.5 FPS.
2. **Strict Dependency on Hardware Co-Processors:**
   * **Sonix ISP:** `snx_isp.ko` + `sc2135.ko` (sensor frame ingestion, 3A, debayering).
   * **Sonix Video Codec (VC):** `snx_vc.ko` (hardware H.264 entropy encoding via DMA).
3. **Driver Incompatibility with Modern Kernels:**
   * Vendor modules were engineered against Linux 2.6.35 driver APIs. Modern Linux V4L2 subdevices, DMA mapping, and atomic modesetting differ fundamentally. No open-source reverse-engineered drivers exist.
4. **Architectural Strategy:**
   * **Retain Linux Kernel 2.6.35.12** to preserve 100% of hardware H.264/MJPEG acceleration.
   * **Modernize Userland:** Userland tools, BusyBox, Dropbear SSH, TLS libraries, RTSP server, and web interfaces compiled with a modern Buildroot ARMv5 uClibc cross-compiler toolchain.

---

## 7. Resource Management & Streaming Optimization

On an ARM926EJ-S @ 402 MHz core with ~36 MB usable RAM (`MemTotal`):

1. **Zero-Copy Streaming Pipeline:**
   * The `snx_vc` hardware encoder delivers H.264 NAL units directly into kernel DMA rings (`/dev/video1`).
   * `snx_rtsp_server_auth` streams device buffers directly across TCP/UDP sockets, avoiding userland memory copies.
2. **Wi-Fi Bandwidth & Rate Control:**
   * The Realtek 8188eu (802.11n 2.4 GHz) experiences packet retransmissions and interrupt spikes when bandwidth exceeds 4 Mbps.
   * **Calibrated Video Profile:**
     * Resolution: 1920x1080 @ 25 FPS (SC2135 sensor ceiling at 1080p; ISP and encoder both capped).
     * Bitrate: **1500 to 2048 kbps** (CBR / capped VBR).
     * GOP (Group of Pictures): **25** (equal to the frame rate: 1 I-frame per second).
3. **Low-Overhead Audio & Codec Front-End (Sigma-Delta ADC):**
   * Standard **ITU-T G.711 A-law (PCM 8 kHz, 64 kbps)** requires < 0.2% CPU time on ARM9 (avoiding software AAC transcode overhead).
   * **Analog Microphone Stage Calibration:**
     * The integrated Sigma-Delta ADC (`snx_aud_sigma.ko`) starts attenuated or muted by default (`0 dB` or `-12 dB`), yielding an average signal level of `-45.7 dB` (inaudible silence).
     * The hardware mixer controls are initialized at stream start:
       1. `SIG Capture Boost` = `+30 dB` (enum index 3)
       2. `SIG Capture PGA` = `+24.0 dB` (enum index 25)
       3. `PCM Capture Channel0 Gain` = `18` (digital stage, 0–20)
       4. `PCM Capture Channel0 Gain-Switch` = `ON (1)`
       5. `PCM Capture Channel0 Mute-Switch` = `OFF (0)`
     * This brings conversational dialogue to **`-23.6 dB`** average with peaks at **`-9.9 dB`** (clean speech headroom without clipping).
4. **In-Memory Volatile Paths:**
   * `/var/run`, `/var/log`, `/var/lock`, and `/tmp` are mounted as tmpfs in RAM to eliminate MicroSD write wear and prevent I/O wait latency.

---

## 8. Safe 3-Phase Deployment Pipeline

```mermaid
flowchart LR
    A["Phase 0<br>Full Bit-by-Bit Flash Backup<br>(COMPLETED)"] --> B["Phase 1<br>RootFS Overlay via MicroSD<br>(Zero Flash Risk)"]
    B --> C["Phase 2<br>SPI NOR Flashing<br>(mtd2 RootFS Only)"]
```

### Phase 0: Full Partition Backup (COMPLETED & VERIFIED)
- Taken with [`backup_flash.sh`](../../backup_flash.sh) (read-only). The dumps are per-camera and git-ignored, see [`stock_firmware/backup_flash_mtd/`](../../stock_firmware/backup_flash_mtd/). The hashes below are from the maintainer's unit on 2026-10-31; `mtd4` drifts over time.
- Cryptographic MD5 checksum verification:
  - `mtd0.bin` (768 KB): `da8e146b122a2f2b55ab4d0cf51ec20c`
  - `mtd1.bin` (3 MB): `1a7a8a614f53ca075d42d1afd5520825`
  - `mtd2.bin` (7 MB): `054c87fd7f9026870af8d34c2327d81b`
  - `mtd3.bin` (4 MB): `fec6577cc1c2049ec0ce22dfd170c8f6`
  - `mtd4.bin` (1 MB): `dfdb9a9e105522c05333d72aee91aad3`
  - `mtd5.bin` (256 KB): `f5460b919b93fe2b5a3a0000847a2f61`
  - `full_flash_16mb.bin` (16 MB): `0410ac95f9a8cd5a9f658c7b35ae99b5`

### Phase 1: MicroSD RootFS Deployment (Active Workflow)
1. System tree resides on Partition 2 (`mmcblk0p2`) of the MicroSD card.
2. Kernel executes pivot/chroot via `pivot_boot.sh`.
3. In case of failure, removing the MicroSD restores stock operation immediately.

### Phase 2: Direct SPI NOR Flashing (Optional Permanent Step)
1. Pack rootfs into CramFS/SquashFS $\le$ 7 MB (`0x00700000`).
2. Write strictly to `mtd2`:
   ```bash
   flash_eraseall /dev/mtd2
   cat custom_rootfs.cramfs > /dev/mtdblock2
   ```
3. `mtd0` (U-Boot), `mtd1` (Kernel), `mtd3` (Rescue), and `mtd5` (Userconfig) remain untouched.

---

## 9. Repository Layout

```text
xiaofang-secure-hacks/
├── docs/
│   ├── user/INSTALL.md
│   ├── technical/ (ARCHITECTURE, BOOT_AND_MICROSD, CONTRIBUTING, *_STUDY.md)
│   └── project/ (STATUS, BACKLOG, JOURNAL)
│
├── stock_firmware/              # Untouched vendor factory artifacts
│   ├── backup_flash_mtd/        # Bit-by-bit raw flash dumps (mtd0..mtd5, MD5SUMS)
│   ├── downgrade_recovery/      # FIRMWARE_660R.bin (recovery downgrade image ≤ 3.0.3.56)
│   └── extracted_etc/           # Unpacked stock /etc partition assets
│
├── src/                         # Compilable C/C++ source code
│   ├── Makefile                 # Source subsystem build orchestrator
│   ├── snx_rtsp_server/         # Live555-based RTSP streaming server with Digest Auth
│   ├── snx_snapshot/            # Standalone on-demand snapshot capture utility
│   └── audio_diag/              # ALSA audio diagnostic and mixer tuning utility
│
├── tests/                       # Unit test suite for critical DSP and protocol modules
│   ├── test_alaw.cpp            # ITU-T G.711 A-law encoding validation
│   ├── test_dsp_filter.cpp      # 4th-order Butterworth acoustic filter validation
│   ├── test_h264_sps.cpp        # H.264 SPS parsing and SDP parameterization check
│   ├── hil_test_suite.py        # Hardware-in-the-loop qualification suite (runs against the camera)
│   └── rtsp_probe.py            # Dependency-free RTSP client (fallback when ffmpeg is absent)
│
├── custom_os/                   # XiaoFang Secure OS standalone distribution
│   ├── boot/                    # Bootloader trigger scripts (pivot_boot.sh, snx_autorun.sh)
│   ├── buildroot_configs/       # Board defconfig for ARM926EJ-S
│   ├── rootfs_overlay/          # POSIX rootfs tree (bin, sbin, etc, usr, www)
│   └── scripts/                 # Automation and cross-compilation helpers
│
├── prepare_sdcard.sh            # Automated card partitioner and provisioner
├── Makefile                     # Master build orchestration Makefile
└── README.md                    # Primary repository overview and developer guide
```

---

## 10. Acknowledgements & Technical References

* **Jan D. ([@jandhe](https://medium.com/@jandhe)):** Documentation on factory recovery and extraction of `FIRMWARE_660R.bin`.
* **Sam Taplin ([@samtap](https://github.com/samtap)):** Initial reverse engineering of Sonix SN98600 SoC and discovery of the `snx_autorun.sh` trigger.
* **David Beitey ([@davidjb](https://github.com/davidjb)):** Adaptation of Live555 streaming engine with Sonix V4L2 device nodes.
* **Antônio ([@anmaped](https://github.com/anmaped)):** Early Buildroot board configurations and Sonix memory mapping research.
* **alienatedsec ([@alienatedsec](https://github.com/alienatedsec)):** Framerate control and buffer stability enhancements.
* **Live Networks, Inc. (LIVE555):** RFC 2326 streaming reference implementation.
* **Bootlin (Free Electrons):** Stable `armv5-eabi--uclibc` toolchains making modern cross-compilation viable.
* **Home Assistant, Frigate & go2rtc Communities:** Continued commitment to open-source smart surveillance and local data sovereignty.
