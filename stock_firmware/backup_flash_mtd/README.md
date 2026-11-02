# Complete SPI NOR Flash Backup for Xiaomi XiaoFang Camera

This directory contains raw binary dumps of the MTD partitions extracted directly from the physical camera via SSH / `dd`:

- `mtd0.bin`: U-Boot 2011.09 bootloader (768 KB)
- `mtd1.bin`: Linux Kernel 2.6.35.12 uImage (3 MB)
- `mtd2.bin`: Original CramFS RootFS (7 MB)
- `mtd3.bin`: Rescue Kernel + Initramfs (4 MB)
- `mtd4.bin`: JFFS2 writable storage /etc (1 MB)
- `mtd5.bin`: UserConfig - Device MAC address `34CE00D571D9` and hardware calibration data (256 KB)
- `full_flash_16mb.bin`: Complete 16 MB (`0x01000000` bytes) binary image mirror of the SPI NOR Flash

## Cryptographic Integrity Verification

To validate dump files against reference hashes:

```bash
cd stock_firmware/backup_flash_mtd
md5sum -c MD5SUMS
```
