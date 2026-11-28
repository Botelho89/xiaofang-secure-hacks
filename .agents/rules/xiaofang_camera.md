# Project Guidelines & Hardware Context: Xiaomi XiaoFang 1S (Sonix SN98600)

This project contains the reverse engineering, embedded firmware customizations, cross-compilation pipeline, and RTSP streaming services for the Xiaomi XiaoFang security camera (Sonix SN98660 / SN98600 SoC).

---

## 1. Network Connectivity & Device Access
* **Camera IP Address**: `192.168.10.110`
* **SSH Remote Access**:
  * User: `root`
  * Password: `ismart12`
  * Direct command: `sshpass -p ismart12 ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null root@192.168.10.110`
* **RTSP Streaming (Port 554)**:
  * Unicast URL: `rtsp://192.168.10.110/unicast`
  * Multicast URL: `rtsp://192.168.10.110/multicast`
* **Web Management Console (Port 80)**:
  * URL: `http://192.168.10.110`
* **Instant JPEG Snapshot**:
  * URL: `http://192.168.10.110/cgi-bin/snapshot.cgi` (requires authenticated web session cookie `fang_sid`)

---

## 2. Hardware Architecture & Operating System Environment
* **SoC**: Sonix SN98660 / SN98600 (ARM926EJ-S CPU, ARMv5TEJ architecture, Little-Endian, no hardware FPU / softfp ABI).
* **Video Sensor**: SmartSens SC2135 (1080p up to 25 fps via `/dev/video1` and `/dev/video2`).
* **RAM**: 64 MB integrated DDR SDRAM.
* **Internal Storage**: 16 MB SPI NOR Flash (`/dev/mtd0` through `/dev/mtd5`).
* **Secondary Storage (MicroSD Card)**:
  * Partition 1 (`/dev/mmcblk0p1`): FAT32 mounted at `/media/mmcblk0p1` (Stage 1 boot trigger, `snx_autorun.sh`, `wifi.txt`).
  * Partition 2 (`/dev/mmcblk0p2`): EXT2 mounted at `/media/mmcblk0p2` (RootFS overlay, binaries in `/usr/bin/`, libs in `/usr/lib/`, scripts in `/etc/scripts/`).
* **C-Library ABI**: uClibc (0.9.33.2) with 32-bit `time_t` ABI.

---

## 3. Toolchain & Compilation Rules
* **Cross-Compilation Toolchain**:
  * GCC Buildroot ARMv5 uClibc: `armv5-eabi--uclibc--stable-2024.05-1`
  * Default path: `~/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin` (override with `TOOLCHAIN_PATH`).
  * Toolchain binary prefix: `arm-linux-` (e.g., `arm-linux-g++`, `arm-linux-gcc`, `arm-linux-strip`).
* **Mandatory Compilation Flags**:
  * `-std=gnu++98 -D_GLIBCXX_USE_CXX11_ABI=0`
* **Build Artifact Isolation**:
  * **MANDATORY**: All intermediate compilation artifacts (`.o`, `.a`, `.d`) must remain isolated inside designated `build/` directories. Never pollute source directories (`src/`).
* **uClibc Compatibility Shims**:
  * Compiling with modern GCC toolchains requires shims for `ctype` (`__ctype_b`, etc.) and `secure_getenv` to link against Sonix vendor libraries (`libsnx_isp.so`, `libsnx_audio.so`, `libsnx_vc.so`).

---

## 4. Critical Audio & Video Subsystem Constraints
* **ALSA Microphone Initialization**:
  * At boot, the kernel driver `snx_aud_sigma.ko` leaves the ADC in **MUTE** state with gain set to **0**.
  * Any audio capture binary must explicitly configure `snx_audio_mic_vol_set(0, 18)` (or configured gain) and `snx_audio_mic_vol_set_mute(0, 0)`.
* **Audio Format & SDP Declaration**:
  * Codec: ITU-T G.711 A-law (PCMA), 8000 Hz, mono (Payload Type 8).
  * The RTSP SDP **must strictly declare** `a=rtpmap:8 PCMA/8000/1` for universal client compatibility (VLC, Home Assistant, FFmpeg, browsers).
  * RTP timestamps must advance monotonically by 800 ticks per 100 ms frame.

---

## 5. Security & Safety Directives
* **Strictly forbidden to overwrite SPI NOR Flash (`/dev/mtd*`) directly** without prior review. All development, unit testing, and modifications must execute exclusively from the MicroSD card.
* Maintain clean, atomic Git commits and track all architectural changes.
