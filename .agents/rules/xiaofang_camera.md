# Diretrizes e Contexto do Projeto: Câmera Xiaomi XiaoFang 1S (Sonix SN98600)

Este projeto contém o hack, customizações de sistema, compilação cruzada e servidores de streaming RTSP para a câmera de segurança Xiaomi XiaoFang (SoC Sonix SN98660 / SN98600).

---

## 1. Conexão de Rede e Acesso ao Dispositivo
* **Endereço IP da Câmera**: `192.168.0.201`
* **Acesso SSH**:
  * Usuário: `root`
  * Senha: `ismart12`
  * Comando direto: `sshpass -p ismart12 ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null root@192.168.0.201`
* **Streaming RTSP (Porta 554)**:
  * URL Unicast: `rtsp://192.168.0.201/unicast`
  * URL Multicast: `rtsp://192.168.0.201/multicast`
* **Painel de Controle Web (Porta 80)**:
  * URL: `http://192.168.0.201`
* **Snapshot JPEG Instantâneo**:
  * URL: `http://192.168.0.201/cgi-bin/currentpic.cgi`

---

## 2. Arquitetura de Hardware e Sistema Operacional
* **SoC**: Sonix SN98660 / SN98600 (CPU ARM926EJ-S, arquitetura ARMv5TEJ, little-endian, sem FPU de hardware).
* **Sensor de Vídeo**: Omnivision OV2710 (1080p a até 30 fps via `/dev/video0`).
* **Memória RAM**: 64 MB DDR integrada.
* **Armazenamento Interno**: 16 MB SPI NOR Flash (`/dev/mtd0` a `/dev/mtd5`).
* **Armazenamento Secundário (Cartão MicroSD)**:
  * Partição 1 (`/dev/mmcblk0p1`): VFAT montada em `/media/mmcblk0p1` (Bootstrap, interface web `/media/mmcblk0p1/bootstrap/www/`, scripts de boot).
  * Partição 2 (`/dev/mmcblk0p2`): EXT2 montada em `/media/mmcblk0p2` (Binários customizados em `/data/usr/bin/`, libs em `/data/usr/lib/`, scripts em `/data/etc/scripts/`).
* **C-Library da Câmera**: uClibc antigo (0.9.33.2) com ABI de 32-bit `time_t`.

---

## 3. Toolchain e Regras de Compilação
* **Toolchain de Compilação Cruzada**:
  * GCC Buildroot ARMv5 uClibc: `armv5-eabi--uclibc--stable-2024.05-1`
  * Localização padrão: `/tmp/toolchain_arm/armv5-eabi--uclibc--stable-2024.05-1/bin` ou `~/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin`.
  * Prefixo dos binários: `arm-linux-` (ex: `arm-linux-g++`, `arm-linux-gcc`).
* **Flags de Compilação Obrigatórias**:
  * `-std=gnu++98 -D_GLIBCXX_USE_CXX11_ABI=0`
  * Include headers: `-Isdcard/partition2_ext2/data/usr/include`
  * Libs da câmera: `-Lsdcard/partition2_ext2/data/usr/lib/rtsp_lib`
* **Isolamento de Build**:
  * **MANDATÓRIO**: Todos os arquivos intermediários de compilação (`.o`, `.a`, `.d`) devem ficar estritamente isolados na pasta `build/`. Nunca poluir as pastas de código-fonte (`src/`).
* **Compatibilidade uClibc**:
  * Se compilar com GCC moderno (13/14), são necessários shims de `ctype` (`__ctype_b`, etc.) e `secure_getenv` para compatibilidade com as bibliotecas proprietárias da Sonix (`libsnx_isp.so`, `libsnx_audio.so`).

---

## 4. Particularidades Críticas de Áudio e Vídeo
* **Inicialização do Microfone ALSA**:
  * No boot, o driver de kernel `snx_audio.ko` inicia o conversor ADC em **MUTE** e com volume **0**.
  * Qualquer binário de captura de áudio **deve obrigatoriamente** chamar `snx_audio_mic_vol_set(0, 18)` (ou ganho configurado) e `snx_audio_mic_vol_set_mute(0, 0)` via `libsnx_audio.so`.
* **Formato de Áudio e SDP**:
  * Codec: G.711 A-law (PCMA), 8000 Hz, mono (Payload Type 8).
  * O SDP **deve obrigatoriamente** anunciar `a=rtpmap:8 PCMA/8000/1` para compatibilidade com players (VLC, Home Assistant, FFmpeg, navegadores).
  * Timestamps RTP devem ser rigorosamente monotônicos no envio de áudio para evitar `Non-monotonic DTS`.

---

## 5. Diretrizes de Segurança e Operação
* **Proibido sobrescrever a Flash NOR (`/dev/mtd*`) diretamente** sem validação prévia. Todo o desenvolvimento, testes e hacks devem rodar exclusivamente a partir do cartão MicroSD.
* Sempre preserve backups das configurações originais antes de alterar scripts em `/media/mmcblk0p2/data/etc/`.
* Mantenha commits atômicos e organizados no Git após qualquer alteração relevante.
