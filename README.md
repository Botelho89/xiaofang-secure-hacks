# Xiaomi XiaoFang (iSmartCam 1080p) - Secure OS & Custom Firmware Project

Turn a Xiaomi XiaoFang 1080p camera, abandoned by its cloud service, into a private, local IP camera that works with VLC, Home Assistant, Frigate and any NVR. No cloud, no app, no soldering, and nothing is written to the camera: the new system runs from a MicroSD card.

---

## What you get

* **100% local:** no Xiaomi cloud, no telemetry, no app. Video never leaves your network.
* **Standard RTSP stream:** 1080p25 H.264 video + G.711 audio on port 554, ready for VLC, Home Assistant, Frigate, go2rtc or any NVR.
* **Secure by default:** password-protected stream (RTSP Digest), hardened web console, SSH instead of Telnet/FTP.
* **Automatic night vision:** light sensor + IR-cut filter + IR LEDs, with tuned day/night image profiles.
* **Nothing installed on the camera:** the system runs from the MicroSD card. Remove the card and the camera is stock again.

**Compatible hardware:** Xiaomi XiaoFang 1080p / XiaoFang 1S (also sold as iSmartAlarm Spot), Sonix SN98600 SoC, SC2135 sensor.

---

## Quick Start

You need the camera, a MicroSD card (it will be erased), a card reader and a Linux computer. **Nothing needs to be compiled.** The ready-to-run system is already in this repository.

```bash
sudo apt install git parted dosfstools e2fsprogs
git clone https://github.com/Botelho89/xiaofang-secure-hacks.git
cd xiaofang-secure-hacks
lsblk -d -o NAME,SIZE,MODEL,RM          # find the card, e.g. /dev/sdb
sudo ./prepare_sdcard.sh /dev/sdX       # asks for your 2.4 GHz Wi-Fi
```

1. Insert the card into the camera and power it on. After about a minute the LED shows **solid orange** (online) or **solid blue** (setup hotspot `XiaoFang-XXXX` → `http://192.168.4.1/`).
2. Open `http://<CAMERA_IP>/`, log in as `admin` / `ismart12`, and **change the passwords** (Security and Camera & RTSP pages).
3. Watch: `rtsp://admin:<password>@<CAMERA_IP>:554/unicast` in VLC, ffplay, Home Assistant or Frigate.
4. Back up your camera's flash (read-only): `./backup_flash.sh <CAMERA_IP>`.

If the camera ignores the card (no `custom_boot.log` appears on the card's `FANG_BOOT` partition), its stock firmware is newer than 3.0.3.56. Downgrade it with `sudo ./prepare_sdcard.sh --recovery /dev/sdX` and try again.

**Step-by-step guide with troubleshooting: [docs/user/INSTALL.md](docs/user/INSTALL.md)**

> [!WARNING]
> **Validation status:** so far the OS has only been validated on a camera whose internal `/etc` had already been modified by an earlier [fang-hacks](https://github.com/samtap/fang-hacks) install (`DISABLE_CLOUD=1`, which keeps the vendor cloud app `iSC3S` and the hardware watchdog from starting). On a camera with untouched factory firmware, the vendor cloud app may still start alongside the OS. See [BUG-001 in the backlog](docs/project/BACKLOG.md).

---

## Documentation

| I want to… | Read |
| :--- | :--- |
| Install it on my camera | **[Installation Guide](docs/user/INSTALL.md)** |
| Connect to Home Assistant & motion alerts | **[Home Assistant & Motion Guide](docs/user/HOME_ASSISTANT.md)** |
| Understand how it works | [Architecture & Design](docs/technical/ARCHITECTURE.md), [MicroSD boot internals](docs/technical/BOOT_AND_MICROSD.md) |
| Contribute code | [Contributing](docs/technical/CONTRIBUTING.md) |
| Know what is broken or planned | [Status](docs/project/STATUS.md) · [Backlog](docs/project/BACKLOG.md) · [Journal of findings](docs/project/JOURNAL.md) |

Full index: [docs/README.md](docs/README.md).

---

## Acknowledgements & Community Attribution

This project builds upon reverse engineering discoveries and open-source contributions shared across the embedded Linux community:

* **[Jan D. (@jandhe)](https://medium.com/@jandhe):**
  * Reference post [*"How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera"*](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c), for recovery procedures and preserving [`FIRMWARE_660R.bin`](stock_firmware/downgrade_recovery/FIRMWARE_660R.bin).
* **[samtap](https://github.com/samtap) (Sam Taplin) & [fang-hacks](https://github.com/samtap/fang-hacks) Community:**
  * Pioneering reverse engineering of the Sonix SN98600 SoC in 2016, identifying the `snx_autorun.sh` entry point in build `3.0.3.56`, mapping GPIO registers, and demonstrating early cloud daemon neutralization.
* **[davidjb](https://github.com/davidjb) (David Beitey):**
  * Creation of [`snx_rtsp_server`](https://github.com/davidjb/snx_rtsp_server), integrating Live555 with the Sonix V4L2 device nodes.
* **[anmaped](https://github.com/anmaped) (Antônio):**
  * The [`openfang`](https://github.com/anmaped/openfang) research project, Buildroot compilation tests, and memory mapping documentation.
* **[alienatedsec](https://github.com/alienatedsec):**
  * Buffer stabilization and framerate pacing improvements for [`snx_rtsp_server`](https://github.com/alienatedsec/snx_rtsp_server).
* **[LIVE555 Streaming Media](http://www.live555.com/) (Live Networks, Inc.):**
  * Standard-compliant RFC 2326 RTSP and RFC 3550 RTP/RTCP multimedia streaming engine.
* **[Bootlin](https://toolchains.bootlin.com/):**
  * Publicly maintained cross-compilation toolchains for legacy architectures (`armv5-eabi` with uClibc).
* **Essential Open-Source Projects:**
  * **[BusyBox](https://busybox.net/):** Lightweight UNIX utility suite for resource-constrained systems.
  * **[Dropbear SSH](https://matt.ucc.asn.au/dropbear/dropbear.html) (Matt Johnston):** Memory-efficient SSH server for embedded Linux.
  * **[uClibc-ng](https://www.uclibc-ng.org/):** Low-overhead C standard library.
  * **[FFmpeg Project](https://ffmpeg.org/):** Audio/video validation, codec analysis, and diagnostics.
* **Smart Home & Local Surveillance Communities:**
  * **[Home Assistant](https://www.home-assistant.io/)**, **[Frigate NVR](https://frigate.video/)**, and **[go2rtc](https://github.com/AlexxIT/go2rtc)** for championing local data sovereignty and open automation.
