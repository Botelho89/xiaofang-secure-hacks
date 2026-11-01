# Engenharia Reversa e Arquitetura do Firmware Xiaomi XiaoFang (Sonix SN98600)

Este documento detalha a engenharia do sistema operacional embarcado da câmera **Xiaomi XiaoFang 1080p (iSmartCam)**, extraído diretamente via inspeção em tempo real dos dispositivos MTD e da memória do hardware físico em bancada. Também estabelece a estratégia segura para a criação de um **firmware Linux enxuto e independente** sem risco de brick.

---

## 0. Racionais da Customização e Análise Crítica da Arquitetura Xiaomi

A motivação central deste projeto é a libertação do hardware das amarras do modelo fechado da Xiaomi (Mi Home / Mi Cloud). Abaixo analisamos tecnicamente por que o firmware stock é problemático e quais são os fundamentos da nova arquitetura.

### 0.1 Os Problemas Graves da Arquitetura Original (Stock)

1. **Obsolescência Programada e Fragilidade da Nuvem:**
   * Câmeras IoT de baixo custo dependem inteiramente de servidores remotos mantidos pelo fabricante. Quando a Xiaomi decide descontinuar o suporte a um modelo antigo (End-of-Life) ou atualizar sua API na nuvem, o aplicativo Mi Home para de se comunicar com a câmera, transformando um hardware perfeitamente funcional em lixo eletrônico.
2. **Privacidade e Exposição de Dados Pessoais:**
   * No modelo stock, todo o fluxo de vídeo e áudio é empacotado por bibliotecas proprietárias da TUTK (`libIOTCAPIs.so`, `libAVAPIs.so`) e trafega por servidores na China e instâncias AWS para viabilizar conexões P2P através de NAT transversal (STUN/TURN proprietários). O proprietário da câmera não tem como auditar o tráfego nem garantir que suas imagens não estão sendo interceptadas ou armazenadas remotamente.
3. **Incompatibilidade com o Ecossistema Aberto de Automação:**
   * A Xiaomi não disponibiliza suporte aos padrões abertos da indústria de vigilância e automação: **RFC 2326 RTSP** e **ONVIF**. É impossível utilizar a câmera no **Home Assistant**, em gravadores **NVR** locais, ou em pipelines avançados de inteligência artificial como o **Frigate NVR** (que realiza detecção de pessoas, veículos e animais via Coral TPU ou CPU local).
4. **Saturação Crítica dos Recursos de Hardware:**
   * O SoC Sonix SN98600 possui apenas **64 MB de RAM DDR**, dos quais 22 MB são imediatamente pré-alocados pelo kernel para o ISP e Codec de Vídeo, restando apenas **~42 MB** para todo o sistema operacional e aplicações de usuário.
   * O firmware stock carrega daemons pesados em segundo plano:
     * `/usr/bin/iSC3S/iSC3S`: Processo monolítico de nuvem (~18 MB de memória virtual).
     * `miio_client`: Cliente de mensagens e telemetria da Xiaomi.
     * `test_UP`: Daemon de manutenção e upload.
     * `hotplug`, scripts de monitoramento e dezenas de threads em polling contínuo.
   * Essa sobrecarga esgota a memória utilizável, força o kernel a descartar buffers de disco e mantém o processador ARM9 (@ ~400 MHz) constantemente aquecido, acelerando a degradação dos componentes eletrônicos.
5. **Latência Alta e Quebra de Serviço sem Internet:**
   * Mesmo quando o usuário está conectado na mesma rede Wi-Fi que a câmera, a visualização pelo app da Xiaomi muitas vezes negocia a rota de vídeo via servidores remotos. Se a conexão externa com a internet for interrompida, a câmera fica inacessível.

### 0.2 Os Pilares da Nova Arquitetura

* **100% Local e Autônoma (Zero Cloud):** O tráfego de dados é confinado estritamente à rede local. Não há nenhuma chamada para servidores externos.
* **Abertura e Interoperabilidade:** Stream padrão H.264 + PCM G.711 A-law via RTSP (porta 554), permitindo integração instantânea com Home Assistant, Frigate, go2rtc, Scrypted, Shinobi, Blue Iris, VLC e WebRTC.
* **Segurança Reforçada:** Autenticação Digest no streaming RTSP (`-A usuario:senha`), autenticação web via hash criptográfico SHA3-512 com salt aleatório e proteção contra força bruta.
* **Eficiência e Longevidade do Hardware:** Sem os daemons de nuvem, o consumo de CPU cai para ~5-10% e mais de 25 MB de RAM permanecem livres, mantendo o dispositivo frio e estável para operação ininterrupta (24/7).
* **Garantia Anti-Brick por Design:** Preservação estrita das partições de baixo nível (`mtd0` U-Boot e `mtd3` Rescue), permitindo reversibilidade total e recuperação física via botão de Reset e MicroSD.

---

## 1. Mapeamento da Memória Flash SPI NOR (16 MB)

A câmera utiliza um chip de memória SPI NOR Flash de **16 MB** (`0x01000000` bytes). A tabela de partições MTD ativa e o layout físico extraído do kernel e do U-Boot são:

```
+-------------------------------------------------------------------------------------------------------+
|                                    SPI NOR FLASH 16 MB (0x01000000)                                   |
+--------------+---------------+----------------+----------------+----------------+---------------------+
| mtd0 (768 KB)| mtd1 (3.0 MB) | mtd2 (7.0 MB)  | mtd3 (4.0 MB)  | mtd4 (1.0 MB)  | mtd5 (256 KB)       |
|    uboot     |    kernel     |     rootfs     |     rescue     |      etc       |     userconfig      |
|  0x00000000  |  0x000C0000   |   0x003C0000   |   0x00AC0000   |   0x00EC0000   |     0x00FC0000      |
|     Raw      | uImage (gzip) |  CramFS (RO)   | uImage+initramfs|  JFFS2 (RW)   |    Raw Binary       |
+--------------+---------------+----------------+----------------+----------------+---------------------+
```

### Detalhamento das Partições:

| Partição | Dispositivo | Tamanho | Offset Início | Offset Fim | Tipo / Formato | Descrição Técnica e Função |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`mtd0`** | `/dev/mtd0` | 768 KB (`0xc0000`) | `0x00000000` | `0x000BFFFF` | Bootloader Raw | **U-Boot 2011.09 (Nov 24 2016)** com suporte a driver Sonix SPI/NAND e variáveis de ambiente. |
| **`mtd1`** | `/dev/mtd1` | 3.0 MB (`0x300000`) | `0x000C0000` | `0x003BFFFF` | `uImage` (Kernel) | **Kernel Linux 2.6.35.12** com compressão gzip. Contém os drivers de plataforma e os módulos embutidos da Sonix. |
| **`mtd2`** | `/dev/mtd2` | 7.0 MB (`0x700000`) | `0x003C0000` | `0x00ABFFFF` | **CramFS** (Read-Only) | Sistema de arquivos raiz (`/dev/root`). Contém o `BusyBox v1.22.1`, bibliotecas proprietárias Sonix, daemons da Xiaomi (`iSC3S`) e cópia limpa de fallback (`/root/etc_default`). |
| **`mtd3`** | `/dev/mtd3` | 4.0 MB (`0x400000`) | `0x00AC0000` | `0x00EBFFFF` | `uImage` + Initramfs | **Sistema de Recuperação Hardware**. Kernel e initramfs autônomos acionados pelo U-Boot quando o botão Setup/Reset físico é mantido pressionado na inicialização. |
| **`mtd4`** | `/dev/mtd4` | 1.0 MB (`0x100000`) | `0x00EC0000` | `0x00FBFFFF` | **JFFS2** (Read-Write) | Montado em `/etc`. Única partição da flash gravável em runtime pelo sistema original. |
| **`mtd5`** | `/dev/mtd5` | 256 KB (`0x40000`) | `0x00FC0000` | `0x00FFFFFF` | Raw Binary | Identidade de fábrica do hardware: endereço **MAC** (`34CE00D571D9`), números de série, chaves criptográficas de pareamento da nuvem Xiaomi (`miio`). |

---

## 2. Mapa e Reserva de Memória RAM (64 MB DDR)

O processador **Sonix SN98600** (ARM926EJ-S @ ~400 MHz) possui **64 MB de memória DDR** integrada.

O U-Boot passa estaticamente para o Kernel através dos argumentos de boot (`bootargs`):
```text
console=ttyS0,115200 root=/dev/mtdblock2 init=/linuxrc mem=64M isp=10M vc=12M vo=0M mtdparts=snx-spi:768k(uboot),3072k(kernel),7168k(rootfs),4096k(rescue),1024k(etc),256k(userconfig)
```

### Divisão da Memória RAM:
1. **`isp=10M` (10 MB):** Memória reservada exclusivamente para o **ISP** (Image Signal Processor). Utilizada para processamento dos quadros brutos vindos do sensor SmartSens SC2135 (Demosaicing, Balanço de Branco 3A, OSD, WDR, NR3D).
2. **`vc=12M` (12 MB):** Memória reservada para o **VC** (Video Codec). Utilizada pelos buffers de frames de referência do encoder de hardware H.264/MJPEG.
3. **`vo=0M` (0 MB):** Video Output (desativado, pois a câmera não possui display LCD/HDMI).
4. **Memória Útil do Kernel + Userland:** **~42 MB**.

---

## 3. Matriz de Componentes: Stock da Xiaomi vs. Hack/Nossa Customização

```mermaid
flowchart TD
    subgraph FLASH["SPI NOR Flash (16 MB)"]
        uboot["mtd0: U-Boot 2011.09 (Stock)"]
        kernel["mtd1: Linux 2.6.35.12 (Stock)"]
        rootfs["mtd2: CramFS RO (Stock)"]
        rescue["mtd3: Rescue Kernel (Stock)"]
        etc["mtd4: JFFS2 RW (/etc) [HACKEADO]"]
        userconf["mtd5: MAC & Calibração (Stock)"]
    end

    subgraph SDCARD["Cartão MicroSD"]
        p1["Partição 1 FAT32 (FANG_BOOT)<br>• FIRMWARE_660R.bin<br>• snx_autorun.sh<br>• bootstrap/ (Painel Web)"]
        p2["Partição 2 ext2 (FANG_DATA)<br>• snx_rtsp_server_auth<br>• dropbear (SSH)<br>• bibliotecas dinâmicas"]
    end

    uboot --> kernel
    kernel --> rootfs
    kernel --> etc
    rootfs -->|monta| etc
    etc -->|rc.local chama| p1
    p1 -->|snx_autorun.sh monta| p2
    p2 -->|sobe serviços| RTSP["RTSP Server com Auth"]
    p2 -->|sobe serviços| SSH["Dropbear SSH"]
    p1 -->|sobe interface| HTTP["Web Server Seguro (SHA3)"]
```

### Quadro Comparativo:

| Componente / Função | Firmware Stock da Xiaomi | Nosso Projeto / Hack Atual |
| :--- | :--- | :--- |
| **Bootloader (`mtd0`)** | U-Boot 2011.09 proprietário da Sonix. | **100% Stock** (intocado para garantir segurança total contra brick). |
| **Kernel Linux (`mtd1`)** | Linux 2.6.35.12 com drivers de hardware da Sonix. | **100% Stock** (carrega os drivers oficiais: `snx_isp`, `sc2135`, `snx_vc`). |
| **Sistema Raiz (`mtd2`)** | CramFS de 7 MB com BusyBox e daemons proprietários. | **100% Stock** em disco, porém os daemons de nuvem são neutralizados em runtime. |
| **Daemon de Nuvem Xiaomi** | `/usr/bin/iSC3S/iSC3S` (conecta à nuvem Mi Home via TUTK P2P). | **Desativado** via flag `DISABLE_CLOUD=1` no `/etc/fang_hacks.cfg`. |
| **Script de Inicialização (`/etc/init.d/rcS`)** | Inicializa drivers e roda o daemon da nuvem. | **Modificado**: intercepta a nuvem e desativa o watchdog (`snx_wdt`). |
| **Script Local (`/etc/init.d/rc.local`)** | Script simples que configurava o hostname. | **Modificado**: dispara `/etc/fang_hacks.sh`. |
| **Script de Injeção (`/etc/fang_hacks.sh`)** | Não existia. | **Criado por nós**: detecta e monta a partição ext2 do SD e inicia os serviços. |
| **Ponto de Entrada Hotplug** | Backdoor original da Sonix em `/etc/hotplug/sdcard` executando `snx_autorun.sh`. | **Aproveitado**: orquestra os links simbólicos do novo painel web `/tmp/www/cgi-bin`. |
| **Streaming de Vídeo** | Stream P2P criptografado e proprietário para o app Mi Home. | **Customizado**: `snx_rtsp_server_auth` com digest authentication na porta 554. |
| **Acesso Remoto** | Telnet e FTP abertos sem autenticação adequada. | **Customizado**: SSH Dropbear com senha criptografada; Telnet e FTP bloqueados. |
| **Painel Web (Porta 80)** | Inexistente no stock (ou página insegura vulnerável no hack original). | **Criado por nós**: Interface HTML5/CSS3 com hashing SHA3-512, proteção anti-bruteforce e CSRF. |
| **Visão Noturna / IR-Cut** | Gerenciado internamente pelo aplicativo proprietário. | **Script em Shell**: `fang-ir-control` monitorando o LDR (`gpio_aud read 2`) em tempo real. |

---

## 4. O Sistema de Recuperação Stock (Hardware Safety Net)

Um dos pontos mais importantes identificados na análise reversa é o funcionamento da partição **`mtd3` (Rescue)**:
1. No início do U-Boot, se o botão **Setup/Reset** (conectado a um pino GPIO) estiver aterrado durante o ligamento da placa por ~15 segundos:
   - O U-Boot desvia o boot normal (`mtd1`) e carrega o kernel autônomo presente em `mtd3` (`0x00AC0000`).
2. O sistema de rescue sobe um ambiente Linux mínimo rodando inteiramente na RAM (initramfs).
3. O initramfs do rescue procura na raiz da partição FAT32 do cartão MicroSD um arquivo executável chamado:
   ```text
   FIRMWARE_660R.bin
   ```
4. Este binário é um atualizador compilado pela Sonix com rotinas para reescrever via `/dev/mtd*` as partições de kernel (`mtd1`) e rootfs (`mtd2`), restaurando a câmera de qualquer pane!

> [!IMPORTANT]
> **Garantia Anti-Brick:**
> Enquanto preservarmos a partição `mtd0` (U-Boot) e a partição `mtd3` (Rescue), a câmera **NUNCA** sofrerá "hard-brick", pois o mecanismo físico do botão Setup continuará apto a restaurar qualquer firmware original a partir do cartão MicroSD.

---

## 5. Análise de Plataformas de Build: Buildroot vs. Yocto Project

Avaliamos a viabilidade do **Yocto Project (Poky/OpenEmbedded)** contra o **Buildroot** especificamente para a arquitetura do SoC Sonix SN98600:

| Critério de Engenharia | Yocto Project (Poky) | Buildroot (Recomendado) | Veredito Técnico |
| :--- | :--- | :--- | :--- |
| **Alvo Típico de Hardware** | SoCs modernos (Cortex-A7/A9/A53/A72), 512 MB a 4 GB RAM, storage eMMC/NAND de gigabytes. | Microcontroladores e microprocessadores restritos (ARM9, MIPS, RISC-V), 16 a 64 MB RAM, SPI NOR de 8 a 16 MB. | **Buildroot vence com folga**. O hardware tem apenas 42 MB de RAM livre. |
| **Consumo de Memória RAM em Idle** | ~25 MB a 45 MB (mesmo com SysVinit; impraticável com systemd). | **~4 MB a 6 MB** (BusyBox init + uClibc-ng/musl). | **Buildroot**: no Yocto, o kernel acionaria o OOM Killer imediatamente sob streaming de vídeo. |
| **Tamanho da Imagem Final de Flash** | Dificilmente fica abaixo de 18 a 30 MB sem stripping cirúrgico extremo. | **2.5 MB a 3.5 MB** compactado (SquashFS/CramFS). | **Buildroot**: cabe com folga dentro da partição `mtd2` de 7.0 MB. |
| **Suporte Oficial da Comunidade ao SoC** | Inexistente. Não existe camada `meta-sonix`. Teríamos que criar e manter dezenas de `.bb` e `.bbappend`. | Altamente modular. Fácil inclusão de pacotes customizados, overlays e cross-toolchain externo Bootlin. | **Buildroot**: ciclo de desenvolvimento direto, sem complexidade desnecessária. |
| **Tempo e Peso de Compilação** | 1 a 3 horas, requer 80+ GB de disco para cache de estado sstate e downloads. | 5 a 15 minutos, requer < 5 GB de disco. | **Buildroot**: feedback rápido de compilação. |

---

## 6. Viabilidade de U-Boot e Kernel Modernos (Linux 5.x / 6.x)

### Por que NÃO atualizar o U-Boot (`mtd0`)?
1. **Risco de Hard-Brick Fatal:** Se um U-Boot customizado falhar na inicialização dos registradores de DRAM, clocks PLL ou pinmux, o processador não acorda nem a UART serial. A única forma de recuperação seria dessoldar o chip SPI NOR da placa ou usar uma pinça de teste SOIC-8 com gravador externo CH341A.
2. **Inexistência de Suporte Mainline:** O chip Sonix SN98600 nunca teve código aceito no U-Boot upstream. O código existente é o U-Boot 2011.09 com patches da Sonix.
3. **Função Atendida com Perfeição:** O U-Boot stock inicializa em apenas 300 ms e possui a rede de segurança (`mtd3` rescue via botão Setup). Mantê-lo em `mtd0` é a maior garantia do projeto.

### Por que NÃO migrar para o Kernel Linux 5.x ou 6.x Mainline?
1. **O Gargalo da CPU (ARM926EJ-S @ 400 MHz):**
   * A CPU não possui instruções NEON nem FPU de hardware (é soft-float).
   * O sensor de imagem Full HD (1080p @ 30 FPS) gera ~60 MB/s de dados brutos Bayer.
   * A CPU em software não consegue sequer decodificar/codificar vídeo a 0.5 FPS (o uso de CPU iria para 100% travando o kernel).
2. **Dependência Crítica dos Co-Processadores de Hardware:**
   * **Sonix ISP:** `snx_isp.ko` + `sc2135.ko` (processa e limpa os quadros do sensor).
   * **Sonix Video Codec (VC):** `snx_vc.ko` (encoder H.264 acelerado por hardware via DMA).
3. **A Incompatibilidade de Drivers com Kernels Modernos:**
   * Os módulos `snx_isp` e `snx_vc` foram escritos especificamente para a API de drivers do Kernel 2.6.35. A arquitetura de V4L2 subdevs, gerenciamento de DMA e temporizadores mudou radicalmente no Linux 3.x, 4.x e 5.x.
   * Não existem drivers open-source de engenharia reversa para a aceleração de vídeo do SN98600.
4. **Decisão de Arquitetura:**
   * **Manter a base do Kernel 2.6.35.12** (ou recompilá-lo a partir do BSP limpo da Sonix) para preservar 100% da aceleração de vídeo H.264 por hardware.
   * **Modernizar 100% de todo o restante:** Userland, Busybox, SSH, TLS, servidor RTSP, scripts e painel web construídos com toolchain moderna via Buildroot.

---

## 7. Otimização Extrema de Streaming e Gestão de Recursos

Em um hardware de ~400 MHz com apenas 42 MB de RAM utilizável:

1. **Pipeline Zero-Copy:**
   * O encoder de hardware `snx_vc` deposita os pacotes H.264 diretamente em anéis de DMA (`/dev/video1`).
   * O servidor RTSP (`snx_rtsp_server_auth`) deve transferir os buffers do dispositivo diretamente para os sockets de rede, evitando cópias desnecessárias na memória de espaço de usuário.
2. **Controle de Taxa e Bitrate na Rede Wi-Fi:**
   * Como a câmera utiliza Wi-Fi 2.4 GHz (chip Realtek 8188eu), bitrates excessivos (> 4 Mbps) provocam tempestade de retransmissões de pacotes e fila de interrupções na CPU.
   * **Perfil Otimizado Recomendado:**
     * Resolução: 1920x1080 @ 25-30 FPS.
     * Taxa de Bits: **1500 a 2048 kbps** (CBR ou VBR controlado).
     * GOP (Group of Pictures): **30 a 60** (1 quadro I a cada 1 ou 2 segundos).
3. **Áudio de Baixo Custo e Calibração do Front-End Analógico (ADC Sigma-Delta):**
   * Manter **G.711 A-law / U-law (PCM 8 kHz, 64 kbps)** nativo, com consumo inferior a 1% de CPU (evitar transcodificação AAC em software na CPU).
   * **Diagnóstico e Correção de Ganho do Microfone:**
     * O chip Sonix SN98600 utiliza um conversor analógico-digital Sigma-Delta integrado (`snx_aud_sigma.ko`) para o microfone de eletreto.
     * Por padrão de fábrica no driver de kernel, o pré-amplificador analógico PGA (`SIG Capture PGA`) inicia atenuado ou mudo (`0 dB` ou `-12 dB`), gerando um nível médio de sinal de apenas `-45.7 dB`, que em reprodutores como o `ffplay` soa como silêncio absoluto.
     * Para restaurar a sensibilidade acústica real do microfone ambiente, os seguintes controles ALSA devem ser configurados no início da captura:
       1. `SIG Capture Boost` = `+30 dB` (enum index 3)
       2. `SIG Capture PGA` = `+28.5 dB` (enum index 28)
       3. `PCM Capture Channel0 Gain` = `20` (valor máximo de ganho digital)
       4. `PCM Capture Channel0 Gain-Switch` = `ON (1)`
       5. `PCM Capture Channel0 Mute-Switch` = `OFF (0)`
     * Com essa calibração, o volume médio sobe para **`-23.6 dB`** com pico em **`-9.9 dB`** (nível padrão de transmissão e diálogo, sem saturação/clipping).
4. **Serviços Web em Memória:**
   * Evitar scripts CGI pesados que disparam múltiplos `fork()` e `exec()` a cada requisição.
   * Substituir por um micro-serviço HTTP em C que responda requisições JSON em tempo de execução e sirva páginas estáticas cacheadas no navegador.

---

## 8. As 3 Etapas Seguras de Implementação do Firmware

```mermaid
flowchart LR
    A["Etapa 0<br>Backup Integral Bit-a-Bit<br>(CONCLUÍDO)"] --> B["Etapa 1<br>RootFS Custom via SD Card<br>(Zero Risco de Flash)"]
    B --> C["Etapa 2<br>Gravação na SPI NOR<br>(mtd2 RootFS Apenas)"]
```

### Etapa 0: Backup Integral das Partições (CONCLUÍDO COM SUCESSO)
- Preservado no repositório em [`stock_firmware/backup_flash_mtd/`](stock_firmware/backup_flash_mtd/).
- Tabela de Hashes Criptográficos Verificados:
  - `mtd0.bin` (768 KB): `da8e146b122a2f2b55ab4d0cf51ec20c`
  - `mtd1.bin` (3 MB): `1a7a8a614f53ca075d42d1afd5520825`
  - `mtd2.bin` (7 MB): `054c87fd7f9026870af8d34c2327d81b`
  - `mtd3.bin` (4 MB): `fec6577cc1c2049ec0ce22dfd170c8f6`
  - `mtd4.bin` (1 MB): `dfdb9a9e105522c05333d72aee91aad3`
  - `mtd5.bin` (256 KB): `f5460b919b93fe2b5a3a0000847a2f61`
  - `full_flash_16mb.bin` (16 MB): `0410ac95f9a8cd5a9f658c7b35ae99b5`

### Etapa 1: Validação do Novo RootFS via SD Card (Zero Risco)
1. Compilar o novo RootFS no Buildroot.
2. Descompactar a raiz do sistema na Partição 2 (`mmcblk0p2`) do cartão SD.
3. Disparar `chroot` ou `switch_root` do cartão SD.
4. **Benefício:** Se o novo sistema travar, basta remover o cartão SD e a câmera volta imediatamente ao firmware base funcional.

### Etapa 2: Gravação Definitiva na Flash NOR
1. Empacotar o novo RootFS no formato **SquashFS** ou **CramFS** com tamanho ≤ 7 MB (`0x00700000`).
2. Gravar **estritamente em `mtd2`**:
   ```bash
   flash_eraseall /dev/mtd2
   cat novo_rootfs.cramfs > /dev/mtdblock2
   ```
3. `mtd0` (U-Boot), `mtd1` (Kernel), `mtd3` (Rescue) e `mtd5` (Userconfig) permanecem intactos.
4. **Resultado:** Inicialização instantânea (< 4s) sem necessidade de cartão SD.

---

## 9. Estrutura Padronizada do Repositório

Para garantir clareza e manutenção organizada do projeto, adotamos a seguinte segmentação:

```text
xiaofang-secure-hacks/
├── docs/                        # Documentação técnica, arquitetura e tutoriais
│   ├── ESTUDO_FIRMWARE_LINUX_EMBARCADO.md
│   └── TUTORIAL_DO_ZERO.md
│
├── stock_firmware/              # Artefatos originais de fábrica (intocados)
│   ├── backup_flash_mtd/        # Dumps bit-a-bit (mtd0..mtd5, full_flash_16mb.bin, MD5SUMS)
│   ├── downgrade_recovery/      # FIRMWARE_660R.bin (imagem original de downgrade ≤ 3.0.3.56)
│   └── extracted_etc/           # Cópia dos arquivos originais da partição /etc
│
├── src/                         # Código-fonte compilável
│   ├── snx_rtsp_server/         # Servidor RTSP em C++ com autenticação Digest
│   └── web_interface/           # Interface Web moderna e endpoints API
│
├── custom_os/                   # Sistema Operacional Autônomo (XiaoFang Secure OS)
│   ├── boot/                    # Scripts de disparo e transição de raiz (pivot_boot.sh, snx_autorun.sh)
│   ├── buildroot_configs/       # Defconfig e pacotes para o ARM926EJ-S
│   ├── rootfs_overlay/          # Raiz completa do sistema (RootFS POSIX) com bibliotecas e serviços
│   └── scripts/                 # Scripts de compilação e configuração
│
├── sdcard/                      # Gatilhos leves para cópia manual no MicroSD (Partição 1 FAT32)
│   └── partition1_fat32/        # snx_autorun.sh e ENABLE_CUSTOM_BOOT
│
├── prepare_sdcard.sh            # Script automatizado de particionamento e gravação
└── README.md                    # Documentação mestre e guia rápido
```

---

## 10. Agradecimentos e Referências Técnicas

Este trabalho é sustentado pelo conhecimento acumulado e compartilhado por pesquisadores e desenvolvedores da comunidade open-source internacional:

* **Jan D. ([@jandhe](https://medium.com/@jandhe)):** Artigo [*"How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera"*](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c), pela documentação minuciosa do procedimento de downgrade de firmware para a versão compatível `3.0.3.56` e pela preservação do binário de restauração `FIRMWARE_660R.bin`.
* **Sam Taplin (`samtap/fang-hacks`):** Engenharia reversa inicial do SoC Sonix SN98600, mapeamento dos pinos GPIO e descoberta do vetor de inicialização `snx_autorun.sh`.
* **David Beitey (`davidjb/snx_rtsp_server`):** Adaptação do servidor RTSP com a biblioteca LIVE555 e interface V4L2.
* **Antônio (`anmaped/openfang`):** Estudos de viabilidade de kernel independente, scripts de compilação Buildroot e mapeamento das estruturas de memória da Sonix.
* **alienatedsec (`alienatedsec/snx_rtsp_server`):** Refinamentos de controle de framerate e estabilidade de buffers no streaming.
* **Live Networks, Inc. (LIVE555):** Pelo motor e biblioteca de referência de streaming RTSP/RTP/RTCP RFC 2326.
* **Bootlin (Free Electrons):** Pela infraestrutura de cross-toolchains `armv5-eabi--uclibc` que tornou viável a compilação cruzada moderna.
* **Comunidades Home Assistant, Frigate e go2rtc:** Pelo compromisso contínuo com a soberania de dados, automação residencial e vigilância privada.
