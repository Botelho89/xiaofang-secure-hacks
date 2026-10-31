# XiaoFang Secure OS & Custom Firmware Project

Repositório consolidado de recuperação, segurança e modernização para a câmera **Xiaomi XiaoFang 1080p (iSmartCam)** baseada no processador **Sonix SN98600**.

Este projeto reúne tudo o que a comunidade open-source produziu para esta câmera (`samtap/fang-hacks`, `davidjb/snx_rtsp_server`, correções de live555 e ISP), além de uma **interface Web moderna e responsiva**, **autenticação criptográfica com SHA3-512**, **proteção contra brute-force**, **suporte nativo a senha no RTSP** e **blindagem total contra acessos indevidos**.

---

## 1. Especificações do Hardware

- **Dispositivo:** Xiaomi XiaoFang WiFi Camera (também vendida como iSmartAlarm Spot / Wyze Cam v1).
- **SoC:** Sonix SN98600 (ARM926EJ-S @ ~400 MHz, arquitetura `armv5tejl`).
- **Memória RAM:** 64 MB DDR integrada.
- **Sensor de Imagem:** SmartSens SC2135 (Full HD 1080p @ 30 FPS).
- **Armazenamento Interno:** SPI Flash de 16 MB (`mtd0` a `mtd5`).
- **Sistema Operacional:** Linux 2.6.35.12 com C Library `uClibc` e `BusyBox v1.22.1`.
- **Áudio:** Microfone e alto-falante integrados com suporte a PCM G.711 A-law.
- **Visão Noturna:** Filtro mecânico IR-Cut motorizado + LEDs infravermelhos (850 nm) controlados via GPIO e sensor fotoresistor (LDR).

---

## 2. Estrutura do Cartão MicroSD

O sistema da câmera utiliza duas partições no cartão microSD:

| Partição | Sistema de Arquivos | Rótulo | Tamanho Recomendado | Descrição |
| :--- | :--- | :--- | :--- | :--- |
| **Partição 1 (`mmcblk0p1`)** | FAT32 (vfat) | `FANG_BOOT` | 512 MB | Ponto de entrada do bootloader, scripts de bootstrap (`/bootstrap`), autorun hotplug (`snx_autorun.sh`), arquivos de downgrade (`FIRMWARE_660R.bin`) e nova interface web (`bootstrap/www`). |
| **Partição 2 (`mmcblk0p2`)** | Linux ext2 | `FANG_DATA` | 1 GB ou restante | Diretório `data/` com binários compilados (`busybox`, `dropbear`, `snx_rtsp_server_auth`), bibliotecas dinâmicas (`usr/lib/rtsp_lib`) e scripts de serviço (`etc/scripts/`). |

---

## 3. Segurança Implementada vs. Falhas do Hack Original

| Vetor de Ataque / Recurso | Hack Original (`fang-hacks`) | **Nova Implementação Segura** |
| :--- | :--- | :--- |
| **Painel Web (Porta 80)** | Aberto sem senha; qualquer pessoa na rede podia parar serviços ou reiniciar a câmera. | **Autenticação Obrigatória** via formulário com Salt aleatório + Hash SHA3-512, cookies de sessão `HttpOnly; SameSite=Strict` e proteção **CSRF** em todas as ações. |
| **Ataques de Força Bruta** | Ilimitados. | Bloqueio automático por IP após 5 tentativas incorretas. |
| **Vulnerabilidade Command Injection** | `func.cgi` executava `eval` direto em qualquer parâmetro GET/POST. | Substituído por parser estrito em shell com decodificação limpa via `httpd -d` e sanitização de variáveis. |
| **Stream RTSP (Porta 554)** | Binário original não suportava senha; qualquer cliente na rede assistia ao feed livremente. | **Digest Authentication Ativo:** Binário customizado `snx_rtsp_server_auth` com suporte a `-A usuario:senha` e bibliotecas `libsnx_*` dinâmicas. |
| **Servidor FTP (Porta 21)** | Rodava `ftpd -w /` sem senha, permitindo download/substituição de qualquer arquivo da raiz (incluindo senhas de Wi-Fi). | **Desativado e Bloqueado** permanentemente. |
| **Telnet (Porta 23 / 2323)** | Aberto em texto puro na rede. | **Desativado** em favor do SSH criptografado (`dropbear`). |
| **Controle de Imagem & Visão Noturna** | Apenas script em loop cego. | Controle interativo pelo painel web (Modos: Automático via LDR, Forçar Dia ou Forçar Noite, além de Rotação 180°, Brilho, Contraste, Nitidez, WDR e OSD). |

---

## 4. Mapa de GPIOs e Registradores de Hardware

Para desenvolvedores e automações avançadas via shell script / SSH:

### Visão Noturna e Filtro IR-Cut:
- **Leitura do Sensor de Luz (LDR):**
  ```bash
  gpio_aud read 2
  # Retorna 1 = Claro (Ambiente iluminado)
  # Retorna 0 = Escuro (Necessário ligar LEDs infravermelhos)
  ```
- **Ativar Modo Diurno (Filtro IR-Cut ligado, LEDs apagados, cores ativas):**
  ```bash
  gpio_aud write 1 1 0
  gpio_aud write 0 2 1
  gpio_ms1 -n 2 -m 1 -v 1
  gpio_aud write 1 0 0
  echo 0x40 > /proc/isp/filter/saturation
  ```
- **Ativar Modo Noturno (Filtro IR-Cut recolhido, LEDs acesos, preto e branco):**
  ```bash
  gpio_aud write 1 1 0
  gpio_aud write 0 2 1
  echo 0x0 > /proc/isp/filter/saturation
  gpio_aud write 1 0 1
  gpio_ms1 -n 2 -m 1 -v 0
  ```

### Ajustes do Processador de Imagem (`/proc/isp`):
- **Girar Imagem 180° (Ponta-cabeça):** `echo 0x3 > /proc/isp/mirror-flip/mode` (0x0 = normal, 0x1 = horizontal, 0x2 = vertical).
- **Brilho:** `printf "0x%x\n" <0-128> > /proc/isp/filter/brightness` (Padrão: `0x40`).
- **Contraste:** `printf "0x%x\n" <0-64> > /proc/isp/filter/contrast` (Padrão: `0x20`).
- **Nitidez:** `printf "0x%x\n" <0-6> > /proc/isp/filter/sharpness` (Padrão: `0x3`).
- **Redução de Ruído 3D (NR3D):** `echo 0x1 > /proc/isp/nr3d/enable`
- **WDR / Alcance Dinâmico (DRC):** `echo 0x1 > /proc/isp/drc/enable`
- **Frequência da Rede Elétrica (Anti-Flicker):** `echo 0x3c > /proc/isp/ae/light-freqency-hz` (60 Hz para o Brasil).
- **Texto OSD (Carimbo no Vídeo):**
  ```bash
  echo "Minha Camera" > /proc/isp/osd/0/txt
  echo 0x1 > /proc/isp/osd/0/timestamp
  echo 0x1 > /proc/isp/osd/0/enable
  ```

---

## 5. Como Executar o RTSP Manualmente via SSH

O servidor RTSP é orquestrado pelo script `/media/mmcblk0p2/data/etc/scripts/20-rtsp-server`. Se precisar rodá-lo na linha de comando:

```bash
LD_LIBRARY_PATH=/media/mmcblk0p2/data/usr/lib/rtsp_lib \
/media/mmcblk0p2/data/usr/bin/snx_rtsp_server_auth \
  -W 1920 -H 1080 -Q 15 -b 2048 -F 30 -P 554 -u unicast -a \
  -A admin:sua_senha
```

---

## 6. Integração com o Home Assistant

### Método 1: Generic Camera (`configuration.yaml`)
```yaml
camera:
  - platform: generic
    name: "XiaoFang Câmera"
    stream_source: "rtsp://admin:sua_senha@192.168.0.201:554/unicast"
    rtsp_transport: tcp
    verify_ssl: false
```

### Método 2: WebRTC / go2rtc (Latência Zero)
No add-on ou integração **go2rtc**:
```yaml
streams:
  xiaofang:
    - "rtsp://admin:sua_senha@192.168.0.201:554/unicast#transport=tcp"
```

---

## 7. Como Restaurar um Cartão MicroSD Novo

Consulte o arquivo **[`TUTORIAL_DO_ZERO.md`](TUTORIAL_DO_ZERO.md)** ou execute o script automatizado:

```bash
cd ~/Downloads/xiaofang-secure-hacks
sudo ./prepare_sdcard.sh /dev/sdX
```
*(Substitua `/dev/sdX` pelo dispositivo real do seu leitor de cartão microSD).*


---

## 8. Estrutura de Código-Fonte do Projeto (`src/`)

Para manter o repositório organizado e desacoplado dos binários prontos para gravação no SD card, o código-fonte está estruturado em:

```text
src/
├── snx_rtsp_server/          # Código-fonte completo em C++ do servidor RTSP
│   ├── main.cpp              # Ponto de entrada com a flag -A de autenticação
│   ├── Makefile              # Regras de compilação cruzada para o chip Sonix
│   ├── BUILD_INSTRUCTIONS.md # Manual técnico detalhado de compilação
│   ├── include/              # Cabeçalhos do hardware Sonix (sn98600_v4l2.h, etc.)
│   └── live/                 # Biblioteca LIVE555 Media Server integrada
│
└── web_interface/            # Código-fonte da nova interface Web responsiva
    ├── func.cgi              # Núcleo de autenticação SHA3-512, CSRF e parser seguro
    ├── login                 # Tela de login com proteção anti-força bruta
    ├── status                # Painel de monitoramento do sistema e streaming
    ├── camera                # Ajustes de resolução, taxa de bits e controles ISP
    ├── scripts               # Gerenciador de inicialização de serviços
    ├── network               # Varredura e configuração de redes Wi-Fi
    └── security              # Auditoria, alteração de senhas e reboot seguro
```
