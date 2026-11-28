# MicroSD Boot: How It Works (Reference)

> **Installing for the first time?** Follow **[the Installation Guide](../user/INSTALL.md)**. This page explains what happens under the hood.

XiaoFang Secure OS runs **entirely from the MicroSD card**. The camera keeps booting its own stock kernel from SPI NOR flash. The stock firmware then hands control to the OS on the card through a `chroot`.

---

## 1. Why it is safe

* **This project never writes to the SPI NOR flash** (`mtd0`–`mtd5`). The only flash write in the whole procedure is the optional vendor downgrade to 3.0.3.56, and the camera's own bootloader performs it.
* The stock firmware still boots first and maintains its own writable JFFS2 `/etc` (`mtd4`), so that partition's checksum can change over time. That is normal.
* **Instant rollback:** unplug the camera, remove the card (or delete `ENABLE_CUSTOM_BOOT`), and it boots stock firmware again.

---

## 2. Card layout (created by `prepare_sdcard.sh`)

| Partition | Filesystem | Label | Size | Contents |
| :--- | :--- | :--- | :--- | :--- |
| `p1` | FAT32 | `FANG_BOOT` | 256 MB | `snx_autorun.sh`, `ENABLE_CUSTOM_BOOT`, `wifi.txt.example`, `custom_boot.log` |
| `p2` | ext2 | `FANG_ROOTFS` | rest of the card | The root filesystem (`/`), copied from `custom_os/rootfs_overlay/`, plus `pivot_boot.sh` |

`p1` is FAT32 so you can edit it (for example `wifi.txt`) from Windows or macOS. ext2 has no journal, which keeps writes to the card low. Logs and runtime state live in RAM (`/tmp`).

---

## 3. Boot sequence

1. Stock U-Boot and the Linux 2.6.35 kernel boot from SPI NOR.
2. Stock firmware **≤ 3.0.3.56** mounts `p1` and runs [`snx_autorun.sh`](../../custom_os/boot/snx_autorun.sh).
3. `snx_autorun.sh` mounts `p2` and, if `ENABLE_CUSTOM_BOOT` exists on `p1`, runs [`pivot_boot.sh`](../../custom_os/boot/pivot_boot.sh).
4. `pivot_boot.sh` writes `custom_boot.log` to `p1`, sets up `/proc`, `/sys` and `/dev`, resolves the Wi-Fi configuration (section 4), and starts `/etc/init.d/rcS` inside a `chroot` on `p2`.
5. [`rcS`](../../custom_os/rootfs_overlay/etc/init.d/rcS) stops the vendor cloud daemons, loads the Sonix drivers (ISP, H.264 encoder, audio, Wi-Fi), and starts the services from `/etc/scripts/`: network, SETUP button, log rotation, NTP, SSH (Dropbear), the web console (BusyBox `httpd`), the RTSP server and night-vision control.

---

## 4. Wi-Fi configuration priority

On every boot, `pivot_boot.sh` uses the first of these that exists:

1. **`wifi.txt` on `p1`** (`ssid=...`, `password=...`). It is applied, then **deleted**, so the plaintext password doesn't stay on the card.
2. **`wpa_supplicant.conf` on `p1`** (advanced: a full wpa_supplicant file).
3. **The Wi-Fi saved by the stock firmware** (Mi Home pairing). This is used only while the card's own configuration is still the placeholder.

Otherwise the card keeps its current `/etc/wpa_supplicant.conf`, which holds what you entered in `prepare_sdcard.sh` or saved in the web console.

If that file still contains the placeholder (`YOUR_WIFI_SSID`), the camera opens the **open setup hotspot** `XiaoFang-XXXX` at `192.168.4.1` (LED solid blue). If credentials exist but the router doesn't answer, the camera keeps retrying in the background (LED blinking orange). Holding **SETUP** for 3 seconds switches between client mode and the hotspot.

---

## 5. Reverting to stock firmware

* **Option A:** unplug the camera and remove the card.
* **Option B:** on a computer, delete or rename `ENABLE_CUSTOM_BOOT` on `FANG_BOOT`. The autorun script then leaves the stock system running.
