# Backup Integral da Flash SPI NOR da Câmera Xiaomi XiaoFang

Este diretório contém os dumps raw das partições MTD extraídos diretamente da câmera física via SSH/dd:

- `mtd0.bin`: U-Boot 2011.09 (768 KB)
- `mtd1.bin`: Kernel Linux 2.6.35.12 uImage (3 MB)
- `mtd2.bin`: RootFS CramFS original (7 MB)
- `mtd3.bin`: Rescue Kernel + Initramfs (4 MB)
- `mtd4.bin`: JFFS2 /etc (1 MB)
- `mtd5.bin`: UserConfig - MAC address `34CE00D571D9` e dados de calibração (256 KB)
- `full_flash_16mb.bin`: Imagem binária espelho completa da Flash SPI NOR de 16 MB (`0x01000000` bytes)

## Verificação de Integridade Criptográfica

Para validar os arquivos contra os hashes originais:

```bash
cd stock_firmware/backup_flash_mtd
md5sum -c MD5SUMS
```

