# Como Compilar o `snx_rtsp_server`

Este documento explica como funciona o pipeline de compilação do servidor RTSP para o processador **Sonix SN98600** da Xiaomi XiaoFang.

---

## 1. Arquitetura Alvo

- **CPU:** ARM926EJ-S (ARMv5TE, little-endian, soft-float ou VFPv2).
- **C Library:** `uClibc 0.9.33` (incompatível diretamente com binários compilados para glibc moderna).
- **Kernel:** Linux 2.6.35.12.

---

## 2. Dependências do Código

1. **LIVE555 Media Server:**
   - O código-fonte da biblioteca LIVE555 está incluído no subdiretório `live/`.
   - Para compilar para ARM, a biblioteca deve ser configurada usando o arquivo `live/config.armlinux`.
2. **Bibliotecas Dinâmicas da Sonix (`libsnx_*`):**
   - O executável faz chamadas para funções de compressão e vídeo do driver de hardware através das seguintes bibliotecas compartilhadas:
     - `libsnx_vc.so` (Video Codec H.264)
     - `libsnx_rc.so` (Rate Control)
     - `libsnx_isp.so` (Image Signal Processor)
     - `libsnx_audio.so` (Audio ALSA / G.711)
     - `libsnx_common.so`
     - `libsnxconf.so`
   - *Nota:* Todas essas bibliotecas já estão salvas no nosso projeto em:
     `sdcard/partition2_ext2/data/usr/lib/rtsp_lib/`
3. **Arquivos de Cabeçalho (Headers):**
   - Estão no diretório `include/`:
     - `sn98600_v4l2.h`
     - `sn98600_record_audio.h`
     - `snx_lib.h`

---

## 3. Como a Autenticação Digest foi Implementada em `main.cpp`

No arquivo `main.cpp`, a flag `-A user:pass` é capturada pelo `getopt`:

```cpp
case 'A':
    userpass = optarg;
    user = userpass.substr(0, userpass.find(":"));
    pass = userpass.substr(userpass.find(":") + 1, userpass.length());
    authDB = new UserAuthenticationDatabase;
    authDB->addUserRecord(user.c_str(), pass.c_str());
    break;
```

E na criação do servidor RTSP com o LIVE555:
```cpp
rtspServer = RTSPServer::createNew(*env, rtspPort, authDB, 60);
```

Se `authDB` for nulo (quando `-A` não é passado), o stream fica aberto. Se `authDB` for criado, o LIVE555 exige autenticação HTTP Digest em qualquer tentativa de conexão RTSP (`DESCRIBE`, `SETUP`, `PLAY`).

---

## 4. Passos para Compilação usando o Toolchain Oficial

Se você tiver o toolchain do SDK da Sonix (`arm-linux-gcc` baseado no GCC 4.4.x com uClibc):

1. Exporte as variáveis de ambiente:
   ```bash
   export PATH="/caminho/para/snx_sdk/toolchain/crosstool-4.4.4-100-i686-arm-linux-uclibcgnueabi/usr/bin:$PATH"
   export TARGET="arm-linux"
   export CROSS_COMPILE="arm-linux-"
   ```

2. Compile primeiro a biblioteca LIVE555:
   ```bash
   cd live
   ./genMakefiles armlinux
   make
   cd ..
   ```

3. Compile o executável final:
   ```bash
   make
   ```

4. Reduza o tamanho do binário removendo símbolos de depuração:
   ```bash
   arm-linux-strip snx_rtsp_server
   ```

---

## 5. Como Testar na Câmera

Copie o novo binário diretamente para a câmera via SSH / SCP:

```bash
scp snx_rtsp_server root@192.168.0.201:/media/mmcblk0p2/data/usr/bin/snx_rtsp_server_teste
```

Na câmera via SSH:
```bash
chmod +x /media/mmcblk0p2/data/usr/bin/snx_rtsp_server_teste

LD_LIBRARY_PATH=/media/mmcblk0p2/data/usr/lib/rtsp_lib \
/media/mmcblk0p2/data/usr/bin/snx_rtsp_server_teste -W 1920 -H 1080 -Q 15 -b 2048 -a -A admin:sua_senha
```
