# Installation Guide: From a Stock Camera to XiaoFang Secure OS

> For end users. No programming knowledge needed: you copy a few commands, prepare a card, and plug it into the camera.

This guide takes a Xiaomi XiaoFang 1080p (XiaoFang 1S / iSmartAlarm Spot) that still runs the **stock firmware** and turns it into a local RTSP camera running XiaoFang Secure OS from a MicroSD card.

**Nothing needs to be compiled.** Every binary the camera needs is already in [`custom_os/rootfs_overlay/`](../../custom_os/rootfs_overlay/). You only run one script that prepares the card.

**Nothing is installed on the camera itself.** The OS runs from the card. Take the card out and the camera boots its original firmware again.

---

## What you need

| Item | Notes |
| :--- | :--- |
| XiaoFang camera + 5V/1A micro-USB power supply | A weak USB port or cable causes random reboots. |
| MicroSD card | 8–32 GB, high-endurance if you plan to record 24/7 (tested up to 64 GB). **It will be erased.** |
| USB card reader | |
| A computer (Windows, macOS, or Linux) | On Windows/macOS, flash the prebuilt `.img.gz` with [balenaEtcher](https://etcher.balena.io/) or [Raspberry Pi Imager](https://www.raspberrypi.com/software/). On Linux, you can either flash the `.img.gz` or run `prepare_sdcard.sh`. |
| A paperclip | Only if you need the firmware downgrade (step 4). |
| A 2.4 GHz Wi-Fi network (WPA/WPA2) | The camera's Wi-Fi chip doesn't support 5 GHz or WPA3-only networks. |

Install the tools the script uses (Debian/Ubuntu):

```bash
sudo apt install git parted dosfstools e2fsprogs
git clone https://github.com/Botelho89/xiaofang-secure-hacks.git
cd xiaofang-secure-hacks
```

---

## Overview

```text
1. Prepare the card  ──►  2. Boot the camera  ──►  works?  ──yes──►  5. Log in, change passwords
                                                     │                6. Watch the stream
                                                     no               7. Back up the flash
                                                     ▼
                                       3. Check custom_boot.log
                                       4. Downgrade stock firmware to 3.0.3.56, go back to 2
```

The OS only boots on stock firmware **3.0.3.56 or older**, because later versions removed the `snx_autorun.sh` hook it relies on. You don't need to know your version in advance. Try the card first, and do the downgrade only if the camera ignores it.

---

## 1. Prepare the MicroSD card

### Option A — Flash a prebuilt `.img.gz` (Windows, macOS, or Linux)

1. Download `xiaofang-os-<version>-sdcard.img.gz` from the project releases (or build it on Linux without root via `make sdcard_image`).
2. Open **balenaEtcher** or **Raspberry Pi Imager**, select the `.img.gz` file, pick your MicroSD card, and flash.
3. *(Optional)* Re-insert the card, open the `FANG_BOOT` partition, copy `wifi.txt.example` to `wifi.txt`, and fill in your Wi-Fi `ssid=` and `password=`. If you skip this, the camera opens its `XiaoFang-XXXX` setup hotspot on first boot.

### Option B — Prepare the card directly on Linux (`prepare_sdcard.sh`)

1. Insert the card into the reader and find its device name. Compare the list before and after inserting the card, and check that the size matches:
   ```bash
   lsblk -d -o NAME,SIZE,MODEL,TRAN,RM
   ```
   It is usually `/dev/sdb` (USB reader) or `/dev/mmcblk0` (built-in reader). **Never** pick the disk your computer runs from. The script refuses it, but check anyway.
2. Run the provisioner, using the disk name, **not** a partition (`/dev/sdb`, not `/dev/sdb1`):
   ```bash
   sudo ./prepare_sdcard.sh /dev/sdX
   ```
3. Type `yes` to confirm the erase. When it asks, enter your Wi-Fi name and password.

The card now has two partitions:

| Partition | Format | Label | Contents |
| :--- | :--- | :--- | :--- |
| 1 | FAT32 | `FANG_BOOT` | `snx_autorun.sh` (the boot trigger), `ENABLE_CUSTOM_BOOT`, `wifi.txt.example`, and later `custom_boot.log` |
| 2 | ext2 | `FANG_ROOTFS` | The complete XiaoFang Secure OS |

> **Configuring Wi-Fi later, from any OS:** put the card in any computer and, on the `FANG_BOOT` partition, copy `wifi.txt.example` to `wifi.txt` with your `ssid=` and `password=`. The camera applies it on the next boot and then **deletes `wifi.txt`**, so the password doesn't stay on the card and later changes made in the web console are kept.

---

## 2. Boot the camera

1. Unplug the camera, insert the card into the slot under the base, and plug the power back in.
2. Wait about **1 minute**. The status LED tells you what is happening:

| LED | Meaning |
| :--- | :--- |
| Blinking orange | XiaoFang Secure OS is running and joining your Wi-Fi. |
| Solid orange | Connected to your Wi-Fi. Go to step 5. |
| Solid blue | No Wi-Fi configured: the camera opened its **setup hotspot** (see below). |
| Stock behavior only (voice prompts, Mi Home pairing mode) | The card was ignored. Go to step 3. |

**Setup hotspot.** If the camera has no Wi-Fi credentials, it creates an **open** network called `XiaoFang-XXXX` (the last 4 digits of its MAC address). Connect your phone or laptop to it, open `http://192.168.4.1/`, log in (step 5), open the **Wi-Fi Network** page, scan, pick your network, enter the password and save.

Holding the **SETUP** button for 3 seconds switches between your Wi-Fi and the setup hotspot at any time.

---

## 3. Did the card boot? Check `custom_boot.log`

Unplug the camera, put the card back in your computer and open the `FANG_BOOT` partition:

| What you find | Meaning | What to do |
| :--- | :--- | :--- |
| No `custom_boot.log` | The stock firmware never ran `snx_autorun.sh`. It is newer than 3.0.3.56. | Downgrade (step 4). |
| `custom_boot.log` ending in `successfully launched` | The OS booted. The problem is the network. | Check your Wi-Fi name and password, and that the network is 2.4 GHz. Recreate `wifi.txt` or use the setup hotspot. |
| `custom_boot.log` with `Custom rootfs not found` | Partition 2 is damaged or incomplete. | Run `prepare_sdcard.sh` again or try another card. |

---

## 4. Downgrade the stock firmware to 3.0.3.56 (only if step 3 says so)

This is the **only step that writes to the camera's internal flash**. It uses the vendor's own recovery mechanism in the bootloader, not code from this project. It is the procedure the community has used for years, but don't cut the power while it runs.

1. Turn the same card into a downgrade card. It is erased again and gets a single FAT32 partition with [`FIRMWARE_660R.bin`](../../stock_firmware/downgrade_recovery/FIRMWARE_660R.bin):
   ```bash
   sudo ./prepare_sdcard.sh --recovery /dev/sdX
   ```
   (Manual alternative: format any card as FAT32 and copy `FIRMWARE_660R.bin` to its root. Expected MD5: `12c424a07178dceedb4b05130f736757`.)
2. Unplug the camera and insert the card.
3. Hold the **SETUP** button on the base with a paperclip and plug the power in while holding it.
4. Keep holding for about **15 seconds**, until the LED turns **solid yellow/orange**, then release.
5. Wait **2–3 minutes** without unplugging. The camera flashes the image and reboots on its own.
6. Unplug it, put the card back in your computer, and go back to **step 1** (`sudo ./prepare_sdcard.sh /dev/sdX`).

The downgrade can clear the Wi-Fi the stock firmware remembered. Enter your Wi-Fi in `prepare_sdcard.sh` or use the setup hotspot.

More details: [`stock_firmware/downgrade_recovery/README.md`](../../stock_firmware/downgrade_recovery/README.md).

---

## 5. Find the camera and log in

1. Find the camera's IP in your router's list of connected devices. It may show up without a name. Look for a MAC address starting with `34:CE:00`. From a Linux machine you can also scan for the RTSP port:
   ```bash
   nmap -p 554 --open 192.168.1.0/24     # use your own network range
   ```
2. Open `http://<CAMERA_IP>/` and log in with user **`admin`** and password **`ismart12`**.
3. **Change the default passwords right away:**
   * **Security** page: the new password applies to the web console **and** SSH (`root`).
   * **Camera & RTSP** page: the RTSP stream user and password (default `admin` / `ismart12`).
4. Optional: on the **System** page, set your timezone and the camera hostname.

SSH access: `ssh root@<CAMERA_IP>` (same password as the web console).

---

## 6. Watch the stream

```bash
ffplay -rtsp_transport tcp "rtsp://admin:<RTSP_PASSWORD>@<CAMERA_IP>:554/unicast"
```

* **VLC:** Media → Open Network Stream → the same URL. If the image stutters, set RTSP to TCP in the preferences.
* **Home Assistant / Frigate / go2rtc:** ready-made snippets in [`homeassistant/`](../../homeassistant/).
* **Outside your home:** use a VPN (WireGuard, Tailscale) to reach your home network. **Don't** forward ports 80/554 on your router.

The stream is 1920×1080 H.264 at 25 fps with G.711 A-law audio.

### Limits: how many viewers at once

The camera's Wi-Fi and processor carry about **two 1080p viewers at the same time**.

* **A third viewer is refused** while two are already watching. Players show an error such as `453 Not Enough Bandwidth`. As soon as one viewer disconnects, the slot is free again.
* **Snapshots** (the picture on the web console, `snapshot.cgi`) are refreshed **at most once every 5 seconds**. Requests in between get the latest picture.
* **Best setup for several screens or apps:** let **one** program connect to the camera and share the stream with everything else, for example go2rtc or Frigate (examples in [`homeassistant/`](../../homeassistant/)). Then your phone, TV and NVR all count as a single viewer.

---

## 7. Back up your camera's flash (recommended)

The dumps in this repository's `stock_firmware/backup_flash_mtd/` belong to the maintainer's camera and are **not** published (they are git-ignored). Make a backup of **your** camera. It is read-only and takes about a minute:

```bash
./backup_flash.sh <CAMERA_IP>
```

It copies every flash partition (`mtd0`–`mtd5`) over SSH, checks each copy against an MD5 computed on the camera, and saves everything in `stock_firmware/backup_flash_mtd/<MAC>/`. Keep that folder somewhere safe: `mtd5` holds your unit's MAC address and calibration data. If you already changed the SSH password, run it as `SSHPASS='your-password' ./backup_flash.sh <CAMERA_IP>`.

---

## Everyday use

* **Reboot:** use **Reboot Camera** on the **System** page, or `ssh root@<CAMERA_IP> 'sync && reboot -f'`. A plain `reboot` hangs on this hardware.
* **Go back to stock:** unplug the camera and remove the card, or delete `ENABLE_CUSTOM_BOOT` from the `FANG_BOOT` partition.
* **Update to a newer version (recommended, keeps settings):**
  1. Build a release archive (`make release` -> `build/releases/xiaofang-os-<version>.tar.gz`) or download a release `.tar.gz`.
  2. Open the **System** tab in the web console (`http://<CAMERA_IP>/cgi-bin/system`) -> **Firmware Update (MicroSD)**.
  3. Select the `.tar.gz` file, click **Verify Package** to run a dry-run checksum and syntax check, then click **Install Update** (or push from a PC with `./scripts/deploy_update.sh build/releases/xiaofang-os-*.tar.gz <CAMERA_IP>`).
  4. Your Wi-Fi credentials, passwords, and camera ISP settings are preserved automatically, SPI NOR flash is never written, and a **Rollback** button appears if you ever want to restore the previous version. Userland updates restart only the affected services without rebooting; if boot or network scripts changed, power-cycle the camera when convenient to apply them.
* **Re-image a worn-out or lost card:** run `prepare_sdcard.sh` on a new card. No downloads are needed.

---

## Troubleshooting

| Symptom | Likely cause and fix |
| :--- | :--- |
| Card ignored, no `custom_boot.log` | Stock firmware newer than 3.0.3.56. Do step 4. |
| LED keeps blinking orange | Wrong Wi-Fi password, 5 GHz or WPA3-only network, or the router is out of range. Hold SETUP for 3 s to open the hotspot and fix the Wi-Fi. |
| Video plays but freezes or the camera reboots | Weak power supply or cable. Use a 5V/1A adapter. |
| Player says `401 Unauthorized` | Wrong RTSP user or password in the URL (default `admin` / `ismart12`). |
| Player says `453 Not Enough Bandwidth` | Two viewers are already connected (the maximum). Close one, or share the stream through go2rtc/Frigate. |
| Stream stops and the player reconnects | The Wi-Fi link couldn't keep up for a moment, so the camera dropped that viewer instead of freezing everyone. Move the camera closer to the router, or reduce the bitrate on the Camera & RTSP page. |
| Web console says "Too many invalid attempts" | Login is locked for a while after 5 wrong passwords. Wait for the countdown and retry. |
| Forgot the password | Run `prepare_sdcard.sh` again (this resets everything to the defaults). |

Boot messages are written to `custom_boot.log` (and the previous boot's to `custom_boot.log.1`) on the `FANG_BOOT` partition. Once you have SSH access, `logread` shows the system log.

---

## Credits

- **Jan D. ([@jandhe](https://medium.com/@jandhe)):** [*How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera*](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c), which documents the recovery procedure and `FIRMWARE_660R.bin`.
- **Sam Taplin ([@samtap](https://github.com/samtap)):** [fang-hacks](https://github.com/samtap/fang-hacks), which discovered the 3.0.3.56 autorun hook.
- **David Beitey ([@davidjb](https://github.com/davidjb)):** initial Live555 integration with the Sonix V4L2 devices.
