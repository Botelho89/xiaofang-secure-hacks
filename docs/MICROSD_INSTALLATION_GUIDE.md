# Safe Test Boot & MicroSD Provisioning Manual

This document provides step-by-step instructions for the **safe test boot** procedure of the custom operating system for the Xiaomi XiaoFang 1S (Sonix SN98600 SoC), running **100% from a dedicated MicroSD card**.

---

## 1. Why is this Method 100% Brick-Proof?

* **NOR Flash Writes Prohibited:** No internal SPI NOR flash partitions (`mtd0` through `mtd5`) are written to or modified during operation.
* **Fault Isolation:** The custom operating system (rootfs overlay, shared libraries, BusyBox utilities, Dropbear SSH, and RTSP streaming server) runs entirely from Partition 2 (`ext2`) of the MicroSD card.
* **Instant Hardware Rollback:** If a kernel panic, memory exhaustion, or service lockup occurs, simply power down the camera (unplug 5V micro-USB) and **remove the MicroSD card**. Upon the next power cycle, the camera executes stock vendor firmware directly from internal SPI flash without persistence.

---

## 2. MicroSD Card Partition Scheme

| Partition | Filesystem | Volume Label | Capacity | Functionality |
| :--- | :--- | :--- | :--- | :--- |
| **Partition 1 (`p1`)** | FAT32 | `FANG_BOOT` | 256 MB | Hotplug autorun entrypoint (`snx_autorun.sh`), configuration files, and boot trigger (`ENABLE_CUSTOM_BOOT`). |
| **Partition 2 (`p2`)** | Linux ext2 | `FANG_ROOTFS` | Remaining space | Complete root filesystem (`/`) for XiaoFang Secure OS. |

---

## 3. Provisioning Procedure on Host PC

When connecting the MicroSD card to your host Linux workstation via a card reader:

### Step 1: Identify Block Device
List detected block devices in the terminal:
```bash
lsblk -d -o NAME,SIZE,MODEL,TRAN,TYPE
```
*(Identify the device identifier, such as `/dev/sdb` or `/dev/mmcblk0` — NEVER select host system disks such as `/dev/nvme0n1` or `/dev/sda`).*

### Step 2: Run the Automated Provisioner
```bash
cd xiaofang-secure-hacks
sudo ./prepare_sdcard.sh /dev/sdX
```
*(Replace `/dev/sdX` with your verified block device).*

The script prompts for confirmation (`yes`), creates the MBR partition table, formats FAT32 and ext2 partitions, synchronizes the rootfs overlay, and enforces POSIX ownership and permissions.

### Step 3: Wi-Fi Network Setup
The provisioning pipeline supports three Wi-Fi onboarding methods:
* **Interactive Prompt:** `prepare_sdcard.sh` prompts for SSID and WPA-PSK passphrase during formatting.
* **Offline File:** On Windows/macOS, create a plain text file named `wifi.txt` on the FAT32 partition containing `ssid=...` and `password=...`.
* **Stock Flash Inheritance:** If previously associated via the official Mi Home app, credentials stored in internal flash will be imported automatically.
* **Auto-AP Recovery Fallback:** If Wi-Fi association fails or no credentials exist, the camera spawns an unencrypted recovery hotspot named `XiaoFang-XXXX` on subnet `192.168.4.1` with a captive management portal.

### Step 4: Boot on Camera
1. Safely unmount and flush write buffers:
   ```bash
   sync
   ```
2. Insert the MicroSD card into the slot under the XiaoFang base.
3. Connect power (5V / 1A micro-USB).
4. Boot sequence timeline (10 to 15 seconds):
   * Stock U-Boot and Linux 2.6.35 kernel boot from SPI NOR;
   * Kernel mounts MicroSD FAT32 partition and executes `snx_autorun.sh`;
   * The autorun trigger pivots filesystem execution (`chroot`) into Partition 2 (`/media/mmcblk0p2`);
   * System init launches BusyBox, Dropbear SSH, Lighttpd/BusyBox HTTPD, and `snx_rtsp_server_auth`.
5. Identify the camera's DHCP lease on your router and connect via SSH:
   ```bash
   ssh root@<CAMERA_IP>
   ```
   *(Default password: `ismart12`)*

---

## 4. Reverting to Stock Firmware

To immediately exit custom OS execution:
* **Option A:** Unplug the micro-USB cable and eject the MicroSD card.
* **Option B:** Insert the card into a computer, access the FAT32 partition, and delete or rename `ENABLE_CUSTOM_BOOT`. On reboot, the bootloader hotplug script ignores custom pivoting and keeps running the vendor environment.
