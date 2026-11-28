# SPI NOR Flash Backups

Run [`backup_flash.sh`](../../backup_flash.sh) once your camera is running XiaoFang Secure OS, and keep the result somewhere safe:

```bash
./backup_flash.sh <CAMERA_IP>
```

The script is **read-only**. It streams each MTD partition over SSH, checks its size against `/proc/mtd`, and checks its MD5 against one computed on the camera. The files go to `stock_firmware/backup_flash_mtd/<MAC>/`:

| File | Partition | Size |
| :--- | :--- | :--- |
| `mtd0.bin` | U-Boot 2011.09 bootloader | 768 KB |
| `mtd1.bin` | Linux 2.6.35.12 kernel (uImage) | 3 MB |
| `mtd2.bin` | Stock root filesystem (CramFS) | 7 MB |
| `mtd3.bin` | Rescue kernel + initramfs | 4 MB |
| `mtd4.bin` | Writable stock `/etc` (JFFS2) | 1 MB |
| `mtd5.bin` | User config: this unit's MAC address and calibration data | 256 KB |
| `full_flash.bin` | All of the above concatenated (16 MB image) | 16 MB |
| `MD5SUMS`, `proc_mtd.txt` | Checksums and the partition table they were taken from | |

Verify a backup later with `md5sum -c MD5SUMS` inside its folder.

**The `.bin` files are git-ignored on purpose.** They are unique to each camera (`mtd5`) and contain that camera's stock configuration, which can include Wi-Fi credentials (`mtd4`). Never commit or share them.

`mtd4` changes over time, because the stock firmware still boots first and writes its own `/etc`. The other partitions should stay identical between backups.

The `MD5SUMS` file at this level is the maintainer's own camera backup from 2026-10-31. It is kept as a reference for the read-only partitions (`mtd0`–`mtd3` match any unit running stock 3.0.3.56 from the same image), not as something to compare your `mtd4`/`mtd5` against.
