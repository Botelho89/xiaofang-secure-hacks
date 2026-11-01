# Xiaomi XiaoFang (iSmartCam 1080p) - Secure OS & Custom Firmware Project

Repositório completo de engenharia reversa, recuperação, arquitetura e desenvolvimento de firmware customizado seguro para a câmera de segurança **Xiaomi XiaoFang 1080p** (também conhecida como **iSmartAlarm Spot** e baseada na mesma plataforma de hardware da **Wyze Cam v1**), equipada com o processador **Sonix SN98600** (ARM926EJ-S).

---

## Sumário
1. [Propósito do Projeto e Racionais da Customização](#1-propósito-do-projeto-e-racionais-da-customização)
   - [Problemas do Firmware Original (Stock) da Xiaomi](#11-problemas-do-firmware-original-stock-da-xiaomi)
   - [A Nova Abordagem: Firmware Aberto e 100% Local](#12-a-nova-abordagem-firmware-aberto-e-100-local)
   - [Matriz de Prós e Contras](#13-matriz-de-prós-e-contras)
2. [Requisito Obrigatório de Firmware (≤ 3.0.3.56) e Downgrade](#2-requisito-obrigatório-de-firmware--30356-e-downgrade)
3. [Estrutura Completa do Repositório](#3-estrutura-completa-do-repositório)
4. [Especificações Técnicas do Hardware](#4-especificações-técnicas-do-hardware)
5. [Mapeamento de Memória e Estratégia Anti-Brick](#5-mapeamento-de-memória-e-estratégia-anti-brick)
6. [Subssistemas de Hardware e Calibração](#6-subssistemas-de-hardware-e-calibração)
   - [Vídeo (H.264 1080p30 via Aceleração de Hardware)](#61-vídeo-h264-1080p30-via-aceleração-de-hardware)
   - [Áudio (ADC Sigma-Delta e Calibração de Ganho)](#62-áudio-adc-sigma-delta-e-calibração-de-ganho)
   - [Visão Noturna (Filtro IR-Cut e Sensor LDR)](#63-visão-noturna-filtro-ir-cut-e-sensor-ldr)
7. [Segurança e Diferenciais vs. Hacks Antigos](#7-segurança-e-diferenciais-vs-hacks-antigos)
8. [Como Utilizar e Reproduzir](#8-como-utilizar-e-reproduzir)
   - [Preparação Rápida de um Novo Cartão MicroSD](#81-preparação-rápida-de-um-novo-cartão-microsd)
   - [Acesso ao Stream RTSP](#82-acesso-ao-stream-rtsp)
   - [Integração com Home Assistant / Frigate](#83-integração-com-home-assistant--frigate)
9. [Documentação Complementar](#9-documentação-complementar)
10. [Agradecimentos e Créditos](#10-agradecimentos-e-créditos)

---

## 1. Propósito do Projeto e Racionais da Customização

O ecossistema original da câmera foi concebido exclusivamente para uso associado ao aplicativo para celular **Mi Home** (Xiaomi Home), dependente de servidores em nuvem proprietários da Xiaomi. 

Este projeto foi criado para **libertar o hardware dessa dependência**, transformando uma câmera proprietária e potencialmente descartável em uma **câmera de segurança IP autônoma, de padrão aberto (RFC 2326 RTSP), 100% local, altamente eficiente e segura**.

```mermaid
flowchart TD
    subgraph STOCK["FIRMWARE STOCK (Original Xiaomi)"]
        A1["Sensor SC2135 + Microfone"] --> B1["Kernel + Daemons Proprietários<br>(iSC3S, miio_client, test_UP)"]
        B1 --> C1["Servidores em Nuvem (China/AWS)<br>TUTK P2P / Mi Cloud"]
        C1 --> D1["App Mi Home Fechado<br>(Latência, Assinatura, Risco de Descontinuação)"]
    end

    subgraph CUSTOM["NOSSA ABORDAGEM (100% Local & Segura)"]
        A2["Sensor SC2135 + Microfone"] --> B2["Aceleração ISP/VC + Driver ALSA<br>(Ganhos Calibrados)"]
        B2 --> C2["snx_rtsp_server_auth + Web Server<br>(Autenticação Digest & SHA3-512)"]
        C2 --> D2["Rede Local Direta<br>(Home Assistant, Frigate, NVR, VLC, WebRTC)"]
    end
```

---

### 1.1 Problemas do Firmware Original (Stock) da Xiaomi

1. **Obsolescência Programada e Descontinuação de Suporte:**
   * Câmeras de gerações anteriores frequentemente perdem compatibilidade com novas versões do aplicativo Mi Home ou deixam de conectar quando servidores legados de autenticação são desativados pelo fabricante, transformando hardware funcional em lixo eletrônico.
2. **Privacidade e Vigilância de Terceiros:**
   * Todo o tráfego de áudio e vídeo trafega obrigatoriamente por infraestrutura de terceiros na nuvem (servidores na China e instâncias AWS), utilizando protocolos P2P fechados da TUTK (`libIOTCAPIs.so`, `libAVAPIs.so`). O usuário não tem auditoria nem controle sobre quem acessa suas imagens.
3. **Incompatibilidade com o Ecossistema Open-Source e Automação Residencial:**
   * O firmware stock não fornece suporte a protocolos padrão de mercado como **RTSP (Real-Time Streaming Protocol)** ou **ONVIF**. Não é possível integrá-la ao **Home Assistant**, **Frigate NVR** (para reconhecimento facial e de objetos por inteligência artificial), **Shinobi**, **Blue Iris** ou gravadores NVR locais.
4. **Desperdício Extremo de Recursos de Hardware:**
   * A câmera possui apenas 64 MB de memória RAM física (dos quais ~42 MB são utilizáveis pelo sistema operacional).
   * O firmware stock carrega múltiplos processos pesados em segundo plano (`iSC3S`, `miio_client`, `test_UP`, `hotplug`, daemons de telemetria e logs), ocupando a memória e mantendo a CPU ARM9 constantemente sobrecarregada, o que gera calor elevado e travamentos intermitentes.
5. **Latência Elevada e Dependência de Internet:**
   * Para visualizar a imagem da câmera que está na mesma sala, o feed de vídeo precisa viajar até a nuvem e retornar ao smartphone. Se a conexão de internet cair (mesmo com a rede Wi-Fi local funcionando normalmente), o streaming é interrompido.
6. **Vulnerabilidades de Segurança Conhecidas:**
   * O firmware original mantém portas de rede abertas, serviços sem senha ou com credenciais estáticas de fábrica, expondo a rede local a riscos.

---

### 1.2 A Nova Abordagem: Firmware Aberto e 100% Local

Em resposta a esses problemas, desenvolvemos uma arquitetura independente com os seguintes pilares:

* **Privacidade Absoluta (Zero Cloud / Zero Telemetria):** Nenhuma requisição ou pacote de dados sai da rede local. Todos os daemons de nuvem da Xiaomi foram completamente eliminados.
* **Padrão Aberto RTSP:** Disponibiliza stream nativo de vídeo H.264 1080p a 30 FPS e áudio PCM G.711 A-law na porta padrão `554`, compatível universalmente com qualquer NVR, reprodutor ou central de automação.
* **Segurança Reforçada:** Implementação de autenticação Digest no RTSP (`-A usuario:senha`), painel web protegido por hash criptográfico SHA3-512 com salt aleatório, tokens CSRF e bloqueio contra ataques de força bruta.
* **Uso Cirúrgico dos Recursos:** O sistema livre de telemetria opera com consumo de CPU mínimo (~5% a 10% durante streaming contínuo) e deixa dezenas de megabytes de RAM livres, reduzindo drasticamente a temperatura de operação do chip Sonix SN98600.
* **Controle Total do Hardware:** Ajustes finos do sensor em tempo real (visão noturna automática por sensor LDR, inversão de imagem 180°, brilho, contraste, WDR, redução de ruído 3D e calibração de ganho do microfone).

---

### 1.3 Matriz de Prós e Contras

| Critério | Firmware Stock (Xiaomi) | Hacks Legados (`fang-hacks`) | **Nossa Nova Abordagem** |
| :--- | :--- | :--- | :--- |
| **Dependência de Nuvem** | Obrigatória (Mi Cloud / Servidores Externos) | Desativada via script em loop | **Zero Nuvem (100% autônoma e local)** |
| **Protocolo de Vídeo** | Proprietário P2P fechado | RTSP (sem senha, vulnerável) | **RTSP RFC 2326 com Autenticação Digest** |
| **Integração Home Assistant / NVR** | Impossível nativamente | Possível, mas insegura | **Nativa, segura e com latência mínima** |
| **Segurança do Painel Web** | Inexistente (porta 80 com boa/applet) | Aberto sem senha, injeção de comandos | **Autenticação SHA3-512, CSRF e Anti-Bruteforce** |
| **Captura de Áudio (Microfone)** | Funcional apenas no app Mi Home | Transmitia silêncio (ganho atenuado) | **Áudio calibrado (+28.5dB PGA, volume -23.6dB)** |
| **Consumo de Memória / CPU** | Elevado (RAM quase esgotada) | Médio (scripts em polling contínuo) | **Mínimo (~5-10% CPU, dezenas de MB livres)** |
| **Acesso Remoto fora de Casa** | Automático via app (através de servidores terceiros) | Inseguro (abertura de portas no roteador) | **Requer VPN privada (WireGuard/Tailscale)** |
| **Risco de Inutilização (Brick)** | N/A (sistema fechado) | Médio (se scripts tocassem na flash) | **Zero (Boot isolado em MicroSD; flash intacta)** |

> [!NOTE]
> **Sobre o Acesso Remoto:** Enquanto a Xiaomi oferece acesso externo facilitado intermediado por seus servidores na nuvem, nossa abordagem prioriza a soberania e segurança dos dados. O acesso remoto fora de casa deve ser feito através de uma VPN pessoal e segura (como WireGuard ou Tailscale) instalada no roteador ou servidor doméstico, evitando qualquer exposição da câmera à internet pública.

---

## 2. Requisito Obrigatório de Firmware (≤ 3.0.3.56) e Downgrade

> [!IMPORTANT]
> **Único Requisito de Compatibilidade:** Para que o carregamento autônomo do XiaoFang Secure OS funcione pelo cartão MicroSD, a versão do firmware original instalado na memória interna da câmera deve ser **igual ou inferior a 3.0.3.56** (ex: `3.0.3.56`).

### Por que esse requisito existe?
Nas versões de firmware de fábrica posteriores distribuídas pela Xiaomi (como 3.3.x ou superiores), o hook de inicialização automática via montagem de cartão MicroSD (`snx_autorun.sh`) foi intencionalmente bloqueado no sistema operacional da fabricante. Na versão **3.0.3.56**, esse vetor permanece ativo e desimpedido, permitindo acionar a transição de raiz (`pivot_root` / `chroot`) para o cartão MicroSD de forma 100% não-invasiva, sem necessidade de pinos UART, soldas ou risco de corrupção da memória Flash SPI.

### O que fazer se a câmera estiver em uma versão superior?
Caso a sua câmera tenha sido atualizada pelo app oficial ou venha de fábrica com firmware mais recente, basta realizar o procedimento de **downgrade para a versão 3.0.3.56**:

1. Pegue um cartão MicroSD formatado em **FAT32**.
2. Copie o arquivo oficial de downgrade [`FIRMWARE_660R.bin`](stock_firmware/downgrade_recovery/FIRMWARE_660R.bin) diretamente na **raiz do cartão**.
3. Com a câmera desenergizada, insira o cartão MicroSD.
4. Mantenha o **botão Setup/Reset** pressionado na base da câmera com um clipe.
5. Conecte o cabo USB de energia mantendo o botão pressionado por **15 segundos** até o LED traseiro ficar amarelo constante (laranja fixo).
6. Solte o botão e aguarde 2 minutos. A câmera gravará o firmware 3.0.3.56 e reiniciará automaticamente.

Para o passo a passo completo e detalhado, consulte o **[Manual de Downgrade (stock_firmware/downgrade_recovery/README.md)](stock_firmware/downgrade_recovery/README.md)**.

---

## 3. Estrutura Completa do Repositório

O projeto é rigorosamente organizado em diretórios funcionais e isolados:

```text
xiaofang-secure-hacks/
│
├── prepare_sdcard.sh                     # Script mestre automatizado de particionamento e gravação de MicroSD
│
├── custom_os/                            # Sistema Operacional Autônomo (XiaoFang Secure OS)
│   ├── boot/                             # Scripts de disparo e transição de raiz (pivot_boot.sh, snx_autorun.sh)
│   ├── buildroot_configs/                # Configuração do Buildroot para compilação customizada
│   ├── rootfs_overlay/                   # Raiz completa do sistema (RootFS POSIX) com bibliotecas e serviços
│   └── scripts/                          # Scripts auxiliares de build (setup_buildroot.sh)
│
├── src/                                  # Código-fonte aberto compilável
│   ├── snx_rtsp_server/                  # Servidor RTSP em C++ (Live555 + suporte a auth + calibração de ganho)
│   │   ├── main.cpp                      # Ponto de entrada com argumentos de linha de comando
│   │   ├── sn98600_record_audio.cpp      # Captura de áudio ALSA e injeção de ganhos de hardware
│   │   ├── build.sh / Makefile           # Pipeline de compilação isolada dentro de build/
│   │   └── include/                      # Cabeçalhos reconstruídos do chip Sonix SN98600
│   ├── audio_diag.cpp                    # Ferramenta nativa de análise de áudio RMS e controle ALSA
│   └── web_interface/                    # Backend e páginas da interface Web moderna (CGI seguro)
│
├── stock_firmware/                       # Engenharia reversa e recuperação do firmware original
│   ├── backup_flash_mtd/                 # Dump completo de 16MB das partições MTD da SPI Flash
│   ├── downgrade_recovery/               # Imagem FIRMWARE_660R.bin (v3.0.3.56) e manual de downgrade
│   ├── extracted_etc/                    # Configurações originais extraídas
│   ├── hardware_binaries/                # Utilitários de hardware da Sonix (gpio, áudio)
│   └── kernel_modules/                   # Drivers de kernel de hardware (.ko)
│
├── homeassistant/                        # Integrações prontas para Home Assistant (go2rtc, generic camera)
├── docs/                                 # Documentação técnica detalhada, arquitetura e tutoriais
├── sdcard/                               # Gatilhos leves prontos para cópia manual no MicroSD (Partição 1 FAT32)
├── .gitignore                            # Filtro estrito para dumps binários pesados e artefatos de build
└── README.md                             # Documentação mestre e guia de referência
```

---

## 4. Especificações Técnicas do Hardware

| Componente | Especificação Técnica | Observações de Engenharia |
| :--- | :--- | :--- |
| **SoC Principal** | **Sonix SN98600** (ARM926EJ-S @ ~400 MHz) | Arquitetura ARMv5TEJ, 16 KB I-Cache, 16 KB D-Cache, Little-Endian. |
| **Memória RAM** | **64 MB DDR** (integrada no encapsulamento) | Particionada estaticamente: 10 MB (ISP), 12 MB (VC), ~42 MB utilizável pelo SO. |
| **Sensor de Vídeo** | **SmartSens SC2135** (CMOS 1/2.7") | Resolução Full HD 1080p (1920x1080), obturador eletrônico rolling shutter. |
| **Armazenamento** | **16 MB SPI NOR Flash** (`0x01000000` bytes) | Dividida em 6 partições MTD (`mtd0` a `mtd5`). |
| **Conectividade** | **Realtek RTL8188EUS** (Wi-Fi 802.11b/g/n) | Módulo USB interno, antena interna integrada na carcaça. |
| **Áudio** | ADC Sigma-Delta integrado + DAC R2R | Microfone de eletreto frontal e alto-falante traseiro (8 ohms, 1W). |
| **Visão Noturna** | Filtro mecânico **IR-Cut** + LEDs IR 850 nm | Motor de passo comutador do filtro e sensor LDR (fotoresistor) na frente. |
| **Porta de Expansão** | Slot para cartão **MicroSD** (TF Card) | Suporte a SDHC (testado com cartões de 8 GB a 32 GB). |

---

## 5. Mapeamento de Memória e Estratégia Anti-Brick

A memória Flash SPI NOR da câmera possui a seguinte organização:

```text
+-------------------------------------------------------------------------------------------------------+
|                                    SPI NOR FLASH 16 MB (0x01000000)                                   |
+--------------+---------------+----------------+----------------+----------------+---------------------+
| mtd0 (768 KB)| mtd1 (3.0 MB) | mtd2 (7.0 MB)  | mtd3 (4.0 MB)  | mtd4 (1.0 MB)  | mtd5 (256 KB)       |
|    uboot     |    kernel     |     rootfs     |     rescue     |      etc       |     userconfig      |
|  0x00000000  |  0x000C0000   |   0x003C0000   |   0x00AC0000   |   0x00EC0000   |     0x00FC0000      |
|     Raw      | uImage (gzip) |  CramFS (RO)   | uImage+initramfs|  JFFS2 (RW)   |    Raw Binary       |
+--------------+---------------+----------------+----------------+----------------+---------------------+
```

### Regras de Ouro Anti-Brick:
1. **`mtd0` (U-Boot) e `mtd3` (Rescue) são 100% Intocáveis:**
   * O U-Boot inicializa a placa e, caso o botão de *Setup/Reset* físico seja mantido pressionado na ligação, ele automaticamente carrega a partição de emergência `mtd3` (Kernel + Ramdisk de resgate), permitindo reflash mesmo em caso de corrupção total do sistema operacional.
2. **Backup Integral Bit-a-Bit Realizado:**
   * Todas as partições estão salvas bit-a-bit em [`stock_firmware/backup_flash_mtd/`](stock_firmware/backup_flash_mtd/) e validadas por hashes criptográficos MD5 (`MD5SUMS`).
3. **Ambiente de Teste 100% Isolado no MicroSD:**
   * Antes de qualquer escrita definitiva na partição `mtd2`, o sistema roda inteiramente a partir da partição 2 do MicroSD (`/dev/mmcblk0p2`), montada como raiz (`/`). A memória flash interna fica em modo de leitura protegido.

---

## 6. Subssistemas de Hardware e Calibração

### 6.1 Vídeo (H.264 1080p30 via Aceleração de Hardware)
* O fluxo de vídeo utiliza os módulos de hardware da Sonix: `snx_isp.ko` (Image Signal Processor) e `snx_vc.ko` (Video Codec).
* Os quadros são capturados do sensor SC2135 em formato YUV420 e codificados diretamente pelo hardware em H.264 (AVC High Profile) a 1920x1080 @ 30 FPS com taxa de bits controlada entre 1500 e 2048 kbps.
* O servidor RTSP recebe os quadros codificados via `/dev/video1` sem necessidade de processamento na CPU.

### 6.2 Áudio (ADC Sigma-Delta e Calibração de Ganho)
O áudio do microfone físico da câmera é digitalizado pelo conversor Sigma-Delta integrado (`snx_aud_sigma.ko`). 

Por padrão de fábrica, o ganho de pré-amplificação iniciava atenuado, gerando sinal inaudível (`-45.7 dB`). Calibramos os circuitos via ALSA e incorporamos diretamente no `snx_rtsp_server`:

```text
[Microfone Físico] 
       │
       ▼
 [SIG Capture Boost: +30 dB] ──► [SIG Capture PGA: +28.5 dB] ──► [PCM Ch0 Gain: 20] ──► [G.711 A-law 64 kbps]
                                                                                              │
                                                                                              ▼
                                                                           Stream RTSP: -23.6 dB (Nítido!)
```

* **Codec:** G.711 A-law (PCM 8 kHz, 1 canal mono, 64 kbps).
* **Consumo de CPU:** < 1% (sem transcodificações pesadas).
* **Nível Acústico:** Elevado de `-45.7 dB` (silêncio) para **`-23.6 dB`** com pico em **`-9.9 dB`** (volume nítido de transmissão sem distorção).

### 6.3 Visão Noturna (Filtro IR-Cut e Sensor LDR)
* **Sensor de Luz Ambiente (LDR):** Leitura direta via registrador GPIO (`gpio_aud read 2`). Retorna `1` (dia/claro) e `0` (noite/escuro).
* **Filtro Mecânico IR-Cut:** Acionado por motor eletromecânico via GPIO. Durante o dia, bloqueia a luz infravermelha para manter as cores naturais. À noite, o filtro é recolhido e os LEDs IR de 850 nm são ligados.
* **Automação:** O serviço [`fang-ir-control`](src/web_interface/camera) monitora o LDR e comuta automaticamente os modos, além de permitir forçar dia ou noite via painel web.

---

## 7. Segurança e Diferenciais vs. Hacks Antigos

Os hacks comunitários legados (como o `fang-hacks` original de 2016) possuíam vulnerabilidades severas que foram corrigidas neste projeto:

1. **Painel Web com Autenticação Forte:**
   * Substituição de páginas abertas por autenticação obrigatória via formulário protegido por **SHA3-512 com salt**, cookies com atributos de proteção `HttpOnly; SameSite=Strict` e tokens **CSRF** em formulários.
2. **Proteção Anti-Brute-Force:**
   * Bloqueio temporário automático de conexões após 5 tentativas incorretas de senha.
3. **Eliminação de Command Injection:**
   * No hack original, `func.cgi` realizava `eval` direto de parâmetros da URL. Reescrevemos o backend em shell com validação estrita de tipos e sanitização contra injeção de comandos.
4. **RTSP com Senha (Digest Authentication):**
   * O servidor original transmitia sem proteção para qualquer IP na rede. O novo binário [`snx_rtsp_server_auth`](src/snx_rtsp_server/main.cpp) exige credenciais (`-A usuario:senha`).
5. **Fechamento de Portas Inseguras:**
   * Servidor FTP desprotegido (`ftpd`) e Telnet em texto puro foram desativados em favor do SSH criptografado (`dropbear`).

---

## 8. Como Utilizar e Reproduzir

### 8.1 Preparação Rápida de um Novo Cartão MicroSD

> [!NOTE]
> Lembre-se: certifique-se de que a câmera esteja no firmware oficial **≤ 3.0.3.56** (consulte a [Seção 2](#2-requisito-obrigatório-de-firmware--30356-e-downgrade)).

Para criar um novo cartão microSD preparado a partir do Linux:

```bash
cd xiaofang-secure-hacks
sudo ./prepare_sdcard.sh /dev/sdX
```
*(Substitua `/dev/sdX` pelo identificador do leitor de cartão, obtido com `lsblk`).*

O script particionará o cartão em:
* **Partição 1 (FAT32):** Gatilhos de boot e scripts de transição.
* **Partição 2 (ext2):** RootFS completo e serviços do sistema operacional autônomo.

Para detalhes passo a passo de primeiro pareamento em câmeras virgens, consulte o **[`TUTORIAL_DO_ZERO.md`](docs/TUTORIAL_DO_ZERO.md)**.

### 8.2 Acesso ao Stream RTSP

Após a câmera inicializar na rede Wi-Fi e obter um endereço IP (ex: `<IP_DA_CAMERA>`, como `192.168.1.100`):

#### No terminal do PC (via ffplay):
```bash
ffplay -rtsp_transport tcp "rtsp://admin:ismart12@<IP_DA_CAMERA>:554/unicast"
```

#### No VLC:
1. Abra **Mídia -> Abrir Fluxo de Rede** (Ctrl + N).
2. Digite: `rtsp://admin:ismart12@<IP_DA_CAMERA>:554/unicast`.
3. Em *Mais Opções*, defina o transporte como TCP.

### 8.3 Integração com Home Assistant / Frigate

#### No `configuration.yaml` do Home Assistant:
```yaml
camera:
  - platform: generic
    name: "XiaoFang Câmera"
    stream_source: "rtsp://admin:ismart12@<IP_DA_CAMERA>:554/unicast"
    rtsp_transport: tcp
    verify_ssl: false
```

#### No Frigate NVR (`config.yml`):
```yaml
cameras:
  xiaofang:
    ffmpeg:
      inputs:
        - path: rtsp://admin:ismart12@<IP_DA_CAMERA>:554/unicast
          input_args: preset-rtsp-generic
          roles:
            - record
            - detect
    detect:
      width: 1920
      height: 1080
      fps: 5
```

---

## 9. Documentação Complementar

* **[Estudo Aprofundado do Firmware e Hardware (ESTUDO_FIRMWARE_LINUX_EMBARCADO.md)](docs/ESTUDO_FIRMWARE_LINUX_EMBARCADO.md):** Engenharia reversa completa da flash MTD, mapas de registradores, pipeline de compilação Buildroot e dimensionamento de memória.
* **[Guia de Instalação e Preparação MicroSD (GUIA_INSTALACAO_MICROSD.md)](docs/GUIA_INSTALACAO_MICROSD.md):** Manual detalhado do particionamento, estrutura de arquivos e montagem do cartão.
* **[Manual de Downgrade de Firmware (stock_firmware/downgrade_recovery/README.md)](stock_firmware/downgrade_recovery/README.md):** Procedimento de downgrade para a versão compatível 3.0.3.56.
* **[Tutorial do Zero (TUTORIAL_DO_ZERO.md)](docs/TUTORIAL_DO_ZERO.md):** Manual prático para recuperar cartões e aplicar em novas câmeras de fábrica.
* **[Instruções de Compilação do Servidor RTSP (BUILD_INSTRUCTIONS.md)](src/snx_rtsp_server/BUILD_INSTRUCTIONS.md):** Como compilar o código C++ com toolchain Bootlin uClibc e Live555.

---

## 10. Agradecimentos e Créditos

Este projeto é fruto da evolução contínua da comunidade internacional de engenharia reversa e software livre. Expressamos nossa sincera gratidão aos desenvolvedores, pesquisadores e mantenedores de projetos cujos estudos, repositórios e atalhos tornaram estas customizações possíveis:

* **[Jan D. (@jandhe)](https://medium.com/@jandhe):**
  * Pelo artigo de referência [*"How to re-purpose a useless iSmartAlarm SPOT (iSC5P) camera"*](https://medium.com/@jandhe/how-to-re-purpose-a-useless-ismartalarm-spot-isc5p-camera-dd68af31996c), pelas instruções claras do procedimento de downgrade de firmware para a versão `3.0.3.56` e pela preservação do binário de recuperação [`FIRMWARE_660R.bin`](stock_firmware/downgrade_recovery/FIRMWARE_660R.bin), permitindo restaurar a compatibilidade de autorun em câmeras com firmwares recentes bloqueados.
* **[samtap](https://github.com/samtap) (Sam Taplin) & Comunidade [fang-hacks](https://github.com/samtap/fang-hacks):**
  * Pelo trabalho pioneiro em 2016 de engenharia reversa da Xiaomi XiaoFang, descoberta da vulnerabilidade/porta de entrada via `snx_autorun.sh` na versão de firmware `3.0.3.56`, mapeamento dos primeiros pinos GPIO do sensor LDR e do motor IR-Cut, e criação do primeiro ecossistema comunitário de scripts para neutralizar os daemons de nuvem.
* **[davidjb](https://github.com/davidjb) (David Beitey):**
  * Pelo repositório [`snx_rtsp_server`](https://github.com/davidjb/snx_rtsp_server), que adaptou os exemplos fechados da Sonix e integrou a biblioteca LIVE555 com o driver V4L2 do kernel Linux, estabelecendo a fundação para o streaming RTSP H.264 aberto nesta arquitetura.
* **[anmaped](https://github.com/anmaped) (Antônio):**
  * Pelo projeto de pesquisa [`openfang`](https://github.com/anmaped/openfang), pelos testes de compilação de sistemas operacionais autônomos via Buildroot e pela minuciosa documentação das interfaces internas do SoC Sonix SN98600.
* **[alienatedsec](https://github.com/alienatedsec):**
  * Pelos refinamentos e correções no [`snx_rtsp_server`](https://github.com/alienatedsec/snx_rtsp_server) na sincronização de buffers de vídeo e controle de framerate.
* **Comunidade [LIVE555](http://www.live555.com/) (Live Networks, Inc.):**
  * Pela implementação de referência robusta e em conformidade estrita com os padrões IETF de streaming multimídia em tempo real (RFC 2326 RTSP e RFC 3550 RTP/RTCP).
* **Equipe do Projeto [Bootlin](https://toolchains.bootlin.com/) (antiga Free Electrons):**
  * Pela disponibilização e manutenção pública de cross-toolchains modernos e de altíssima qualidade para arquiteturas legadas (`armv5-eabi` com uClibc), permitindo compilações limpas de binários C/C++ modernos para o kernel 2.6.35.12 da câmera.
* **Mantenedores de Projetos Open-Source Essenciais:**
  * **[BusyBox](https://busybox.net/):** Por fornecer o canivete suíço fundamental de utilitários UNIX com consumo de memória ínfimo.
  * **[Dropbear SSH](https://matt.ucc.asn.au/dropbear/dropbear.html) (Matt Johnston):** Por disponibilizar um servidor SSH leve, moderno e seguro para sistemas embarcados com restrição severa de RAM.
  * **[uClibc-ng](https://www.uclibc-ng.org/):** Pelo ecossistema de C Library enxuto para sistemas embarcados.
  * **[FFmpeg Project](https://ffmpeg.org/):** Pelas ferramentas indispensáveis de validação de áudio, codecs e medição analítica de streams.
* **Comunidades de Casa Inteligente e Vigilância Local:**
  * Às comunidades do **[Home Assistant](https://www.home-assistant.io/)**, **[Frigate NVR](https://frigate.video/)** e **[go2rtc](https://github.com/AlexxIT/go2rtc)**, que mantêm vivo o ideal da soberania tecnológica, automação 100% local e privacidade doméstica.
