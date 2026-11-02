# Guide: Installation and Bare-Metal Recovery for Xiaomi XiaoFang

This guide details the complete procedure to:
1. **Provision or replace a MicroSD card** if the primary storage burns out or becomes corrupted.
2. **Apply the custom embedded operating system from scratch** onto a factory-stock Xiaomi XiaoFang (Sonix SN98600 SoC).

> [!IMPORTANT]
> **Firmware Compatibility Prerequisite:** Factory firmware stored in the internal SPI NOR flash must be **version 3.0.3.56 or lower**. Subsequent vendor versions disable the `snx_autorun.sh` hotplug execution vector. If your device has a newer vendor build, perform a firmware recovery downgrade to 3.0.3.56 using [`FIRMWARE_660R.bin`](../stock_firmware/downgrade_recovery/FIRMWARE_660R.bin) as outlined in Section 3.

---

## 1. Fast MicroSD Card Provisioning

In the event of flash memory fatigue or card corruption, no external internet downloads are required. All rootfs assets, toolchains, shims, and compiled binaries reside within this repository.

### Prerequisites:
- A high-endurance MicroSD card (8 GB or larger recommended, Class 10 / UHS-I, e.g., SanDisk High Endurance / Kingston Canvas).
- A USB card reader attached to a Linux host.

### Provisioning on Linux:
1. Connect the MicroSD card to the host workstation.
2. Open a shell and navigate to the project directory:
   ```bash
   cd xiaofang-secure-hacks
   ```
3. Identify the target block device node (e.g., `/dev/sdb`, `/dev/sdc`, or `/dev/mmcblk0`):
   ```bash
   lsblk
   ```
4. Run the automated provisioning script:
   ```bash
   sudo ./prepare_sdcard.sh /dev/sdX
   ```
   *(Substitute `/dev/sdX` with your verified block device. The script will partition the card with an MBR layout, format Partition 1 as FAT32, Partition 2 as ext2, and populate the system tree).*
5. The card is now ready for deployment.

---

## 2. Flexible Wi-Fi Network Onboarding

The custom OS includes a 3-tier networking fallback architecture:

### Method A: Interactive Setup (Recommended)
When running `./prepare_sdcard.sh /dev/sdX`, the interactive assistant prompts for your Wi-Fi SSID and WPA-PSK passphrase, committing them directly into `wpa_supplicant.conf`.

### Method B: Cross-Platform File (`wifi.txt`)
Since Windows and macOS cannot write to Linux `ext2` partitions natively, **Partition 1 (`FANG_BOOT`) is FAT32**:
1. Mount Partition 1 on any Windows, macOS, or Linux machine.
2. Create or edit `wifi.txt` in the root of the FAT32 volume:
   ```ini
   ssid=Your_Network_Name
   password=Your_WPA_Passphrase
   ```
3. At boot time, `pivot_boot.sh` parses `wifi.txt` and writes it to `/etc/wpa_supplicant.conf`.

### Method C: Stock Flash Inheritance
If the device was previously associated through the Mi Home app, factory Wi-Fi credentials remain preserved in the internal SPI NOR partition (`/etc/wpa_supplicant.conf`). The bootloader automatically extracts and adopts these credentials.

---

### Emergency Fallback: Automatic Access Point (Auto-AP)
If association fails after 25 seconds or no valid network profile exists:
1. The camera launches an emergency **Access Point (Hotspot)**:
   * **SSID:** `XiaoFang-XXXX` (derived from the MAC address suffix)
   * **Host IP:** `192.168.4.1`
   * **LED Feedback:** Solid Blue
2. Connect a laptop or smartphone to the `XiaoFang-XXXX` Wi-Fi network.
3. Open a browser and navigate to `http://192.168.4.1/`.
4. Navigate to the **Wi-Fi Network** tab, run a site survey (**Scan Networks Now**), select your local network, enter the passphrase, and save. The camera will immediately establish an upstream connection to your router.

---

## 3. Fresh Installation on Factory-Stock Cameras

To deploy on a new, factory-unmodified XiaoFang 1080p camera:

### Step A: Initial Network Pairing
1. Power up the device (5V micro-USB).
2. Use the official **Mi Home** app on your phone to pair the camera with your Wi-Fi network.
3. Identify the DHCP address assigned to the camera on your local router (`<CAMERA_IP>`).

### Step B: Firmware Downgrade (If Version > 3.0.3.56)
*Firmware versions newer than 3.0.3.56 restrict `snx_autorun.sh` execution upon card insertion.*
1. Format Partition 1 of the MicroSD card as FAT32.
2. Copy the downgrade binary [`stock_firmware/downgrade_recovery/FIRMWARE_660R.bin`](../stock_firmware/downgrade_recovery/FIRMWARE_660R.bin) into the root of the FAT32 partition.
3. Unplug camera power.
4. Insert the card into the slot under the base.
5. Depress and hold the physical **Setup/Reset** button with a paperclip.
6. Connect the micro-USB power cable while holding the button for **15 seconds** until the status LED turns solid yellow.
7. Release the button and wait approximately 2 minutes. The camera flashes the image, blinks, and reboots into vulnerable build 3.0.3.56.
*(Binary extraction and flashing sequence documented by Jan D. [@jandhe](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c)).*

### Step C: Booting XiaoFang Secure OS
1. Insert the provisioned MicroSD card with `ENABLE_CUSTOM_BOOT` present.
2. Within 10 seconds, the kernel detects the card and pivots execution to Partition 2.
3. Navigate to the camera web interface:
   ```text
   http://<CAMERA_IP>/
   ```
4. Authenticate:
   - **User:** `admin` (or `root`)
   - **Password:** `ismart12`
5. Navigate to **Security** -> click **Enforce Hardening** to shut down unencrypted Telnet and FTP daemons, and set a unique root password.
6. Under **Camera & RTSP**, tune your preferred bitrate, resolution, and stream credentials.

---

## 4. Hardware Reboot Instructions

1. **Avoid bare `reboot`:** Due to missing watchdog signals in custom chroot setups, standard `reboot` will hang waiting for kernel modules to stop.
2. **Proper SSH Reboot:**
   ```bash
   ssh root@<CAMERA_IP>
   sync && reboot -f
   ```
3. **Web Console Reboot:** Under the **Security** tab, click **Reboot Camera Now** (which invokes atomic `sync && /sbin/reboot -f`).

---

## 5. References & Upstream Attribution

- **Jan D. ([@jandhe](https://medium.com/@jandhe)):** Technical post [*How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera*](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c) for stock recovery procedures and `FIRMWARE_660R.bin` extraction.
- **Sam Taplin ([@samtap](https://github.com/samtap)):** [fang-hacks](https://github.com/samtap/fang-hacks) project for discovering the 3.0.3.56 autorun vulnerability.
- **David Beitey ([@davidjb](https://github.com/davidjb)):** Initial integration of Live555 streaming engine with Sonix V4L2 device nodes.
