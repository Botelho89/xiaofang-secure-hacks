# Firmware Downgrade Procedure (v3.0.3.56)

This directory contains the official stock firmware recovery and downgrade binary: **`FIRMWARE_660R.bin`** (version **3.0.3.56**).

---

## 1. Why Downgrading is Required

The **sole prerequisite** for **XiaoFang Secure OS** to bootstrap from the MicroSD card is that the camera runs a stock factory firmware version **less than or equal to 3.0.3.56**.

In subsequent firmware revisions distributed by Xiaomi / iSmartAlarm (version 3.3.x and above), the automatic script execution hook triggered on storage card mounting (`snx_autorun.sh`) was disabled in the stock initialization routines.

Downgrading to version **3.0.3.56** restores `snx_autorun.sh` execution support, enabling our custom autonomous operating system to pivot root directly from the MicroSD card without requiring UART soldering, physical hardware modification, or destructive flash operations.

---

## 2. Acknowledgements & Credits

We extend our sincere gratitude to **Jan D. ([@jandhe](https://medium.com/@jandhe))** for the reference technical guide and instructions shared with the community:

* **Original Article:** [How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c)

Jan D.'s research was vital in preserving `FIRMWARE_660R.bin` and establishing the reliable flash recovery sequence.

---

## 3. Step-by-Step Downgrade Procedure

### Required Hardware & Tools:
* 1x MicroSD card (formatted as **FAT32**).
* Firmware file [`FIRMWARE_660R.bin`](FIRMWARE_660R.bin) located in this directory.
* A paperclip or SIM ejector pin to press the Setup button.

### Image integrity:
* Size: `10234928` bytes
* MD5: `12c424a07178dceedb4b05130f736757`
* SHA-256: `733858ab906a550989897b20ff345c55a09e8824abe58a933fe1ace994a931e0`

### Procedure:

1. **Storage Card Preparation:**
   * Easiest, from the repository root: `sudo ./prepare_sdcard.sh --recovery /dev/sdX`. It erases the card, creates one FAT32 partition, copies the image and verifies the copy.
   * Manual alternative: format the MicroSD card as **FAT32** and copy `FIRMWARE_660R.bin` directly to the **root of the card** (do not place it inside a subdirectory).
2. **Power Down the Camera:**
   * Disconnect the Micro-USB power cable from the device.
3. **Insert the Storage Card:**
   * Insert the MicroSD card containing `FIRMWARE_660R.bin` into the camera's card slot.
4. **Trigger U-Boot Firmware Recovery:**
   * Using the paperclip, **press and hold the Setup/Reset button** on the camera base.
   * While keeping the button depressed, **connect the Micro-USB power cable**.
   * **Hold the Setup button continuously for 15 seconds**.
   * The status LED will turn **solid amber/orange**.
5. **Automated Flash Programming:**
   * Once the LED is solid amber/orange, release the Setup button.
   * Wait approximately **2 to 3 minutes** without disconnecting power. The internal bootloader flashes the SPI NOR partitions with the 3.0.3.56 recovery image.
6. **Completion & Reboot:**
   * The camera will emit an audible chime/voice prompt and reboot automatically.
   * Factory firmware is now locked to version **3.0.3.56**.
   * Disconnect power, remove the recovery card, and insert your MicroSD card provisioned with **XiaoFang Secure OS**.
