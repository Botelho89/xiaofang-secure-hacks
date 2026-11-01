# Como Compilar o `snx_rtsp_server`

Este documento explica detalhadamente o pipeline de compilação do servidor RTSP para o processador **Sonix SN98600** da Xiaomi XiaoFang (ARM926EJ-S, Linux 2.6.35.12, uClibc).

A compilação foi estruturada de forma **100% isolada e organizada**: todos os arquivos intermediários (`.o`, `.a`, builds do LIVE555) ficam restritos ao diretório `build/`, sem poluir a árvore de fontes.

---

## 1. Arquitetura e Ambiente Alvo

- **Processador:** ARM926EJ-S (ARMv5TE, little-endian, soft-float / VFPv2).
- **C Library:** `uClibc 0.9.33` (32-bit `time_t`, ABI clássica).
- **Kernel:** Linux 2.6.35.12.
- **Toolchain Recomendado:** Bootlin `armv5-eabi--uclibc--stable-2024.05-1` (GCC 13.3.0 com target `armv5-eabi` e `uClibc`).

---

## 2. Estrutura do Projeto e Isolamento em `build/`

```text
src/snx_rtsp_server/
├── build/                 <-- TODA a sujeira da compilação fica aqui dentro
│   ├── live/              <-- Cópia de trabalho e compilação do LIVE555 (.o e .a)
│   ├── objs/              <-- Todos os arquivos .o compilados
│   └── snx_rtsp_server    <-- Binário final executável (stripado e pronto)
├── build.sh               <-- Script mestre de automação da compilação
├── Makefile               <-- Wrapper (chama build.sh ou limpa com `make clean`)
├── compat.cpp             <-- Shims de compatibilidade (__ctype_b, secure_getenv, stubs)
├── include/               <-- Headers da Sonix (reconstruídos) e da aplicação
│   ├── isp_lib_api.h      <-- Declarações do ISP de hardware
│   ├── snx_vc_lib.h       <-- Declarações do Codec de Vídeo e layout de struct snx_m2m
│   ├── snx_rc_lib.h       <-- Declarações de Rate Control e struct snx_rc
│   ├── play_media.h       <-- Stubs do demuxer de arquivos
│   └── snx_lib.h          <-- Parâmetros V4L2
├── live/                  <-- Código-fonte original do LIVE555 (mantido 100% limpo)
└── tools/
    └── patchelf           <-- Utilitário para ajuste do loader ELF
```

---

## 3. Desafios Superados na Compilação

1. **Headers Proprietários da Sonix:**
   - As bibliotecas de hardware (`libsnx_vc.so`, `libsnx_rc.so`, `libsnx_isp.so`) dependem das estruturas `struct snx_m2m` (364 bytes) e `struct snx_rc` (1108 bytes).
   - O layout em memória (offsets exatos de `isp_fd`, `codec_fd`, `width`, `height`, `qp`, `framerate`, `cap_buffers`, `mroi_region`) foi extraído e verificado diretamente contra os binários originais, garantindo compatibilidade binária perfeita.

2. **C++ ABI Mismatch (GCC moderno vs GCC 4.4 antigo da câmera):**
   - O GCC 13 moderno usa a ABI C++11 (`_ZNSt7__cxx11...`) enquanto o `libstdc++.so.6` da câmera é da era do GCC 4.4.
   - Solução: Compilação com `-std=gnu++98 -D_GLIBCXX_USE_CXX11_ABI=0` e linkagem com `-static-libstdc++ -static-libgcc`. Isso incorpora o runtime C++ diretamente no binário e elimina qualquer dependência externa de versão do GCC.

3. **Compatibilidade uClibc (`__ctype_b` e `secure_getenv`):**
   - A biblioteca de áudio `libasound.so` da câmera espera a variável global legada `__ctype_b` (uClibc 0.9.33).
   - O binário moderno chama `secure_getenv` (não presente no uClibc antigo).
   - Ambos foram resolvidos transparentemente em `compat.cpp`.

4. **Remoção de Dependência Sintética `ld-uClibc.so.1`:**
   - O uClibc-ng moderno referencia `ld-uClibc.so.1`, mas a câmera possui `/lib/ld-uClibc.so.0`.
   - O utilitário `tools/patchelf` remove a referência desnecessária do cabeçalho `NEEDED`, permitindo que o interpretador padrão `/lib/ld-uClibc.so.0` carregue o binário sem erros.

---

## 4. Como Compilar

Certifique-se de que o toolchain está em `/tmp/toolchain_arm/armv5-eabi--uclibc--stable-2024.05-1/bin` (ou defina a variável `TOOLCHAIN_PATH`).

Para compilar tudo:
```bash
cd ~/Downloads/xiaofang-secure-hacks/src/snx_rtsp_server
./build.sh
```
Ou simplesmente:
```bash
make
```

Para limpar completamente os arquivos gerados:
```bash
make clean
```

---

## 5. Como Testar na Câmera

Copie o binário compilado para a pasta temporária da câmera:

```bash
scp build/snx_rtsp_server root@192.168.0.201:/tmp/snx_rtsp_server_teste
```

Conecte via SSH e execute para verificar as opções ou iniciar o streaming:

```bash
ssh root@192.168.0.201

# Verificar banner de ajuda e opções:
/tmp/snx_rtsp_server_teste --help

# Iniciar o servidor com autenticação Digest (-A usuario:senha) e Áudio ALaw (-a):
LD_LIBRARY_PATH=/media/mmcblk0p2/data/usr/lib/rtsp_lib \
/tmp/snx_rtsp_server_teste -W 1920 -H 1080 -Q 15 -b 2048 -F 25 -P 8554 -u live -a -A admin:ismart12
```

No computador (Linux / Windows), teste o stream de vídeo e áudio via FFmpeg:

```bash
# Capturar 5 segundos de vídeo 1080p + áudio sincronizado:
ffmpeg -rtsp_transport tcp -i rtsp://admin:ismart12@192.168.0.201:8554/live -t 5 -c copy /tmp/test_av.mkv -y

# Visualizar em tempo real com ffplay:
ffplay -rtsp_transport tcp rtsp://admin:ismart12@192.168.0.201:8554/live
```

---

## 6. Histórico de Melhorias e Auditoria de Código (Code Review)

Durante a auditoria completa do código-fonte em C/C++, foram identificados e corrigidos problemas críticos de estabilidade, segurança e compatibilidade com o kernel Linux 2.6.35 do SoC Sonix SN98600:

1. **Correção de Crash no Áudio ALSA (`libasound.so` SIGSEGV 0x60):**
   - **Causa:** A biblioteca de terceiros `libasound.so` foi compilada contra uClibc 0.9.33 que dependia do símbolo `__ctype_b`. O toolchain moderno não o exportava nativamente, e o shim anterior inicializava `__ctype_b = NULL`, causando dereferência de ponteiro nulo em `snd_card_get_index`.
   - **Correção:** Configurado hook com fallback para a tabela C locale `__C_ctype_b` exportada pela libc, resolvendo 100% dos crashes do módulo de áudio `-a`.

2. **Alinhamento de ABI 32-bit `time_t` e Eliminação de 100% de CPU:**
   - **Causa:** Toolchains de 2024 utilizam por padrão `time_t` de 64 bits (16 bytes para `struct timeval`), enquanto o kernel Linux 2.6.35 e as bibliotecas Sonix (`libsnx_vc.so`) operam com 32 bits (8 bytes). Essa assimetria fazia chamadas como `select()` receberem timeouts zerados e `gettimeofday()` corromper a pilha.
   - **Correção:** O script de build ajusta automaticamente `bits/typesizes.h` para `__SLONGWORD_TYPE`, garantindo que todo o Live555, servidor e drivers operem com precisão de microssegundos nativa. A CPU em repouso caiu de ~89% para apenas ~6% (94% idle)!

3. **Correção do Busy-Loop da Fila Live555 (`deliverFrame`):**
   - **Causa:** Em `AlsaDeviceSource.cpp` e `V4l2DeviceSource.cpp`, `FramedSource::afterGetting(this)` era chamado indevidamente mesmo quando a fila de quadros estava vazia (`isQueueEmpty == true`), violando o contrato do Live555 e disparando requisições recursivas infinitas.
   - **Correção:** `afterGetting(this)` agora só é disparado quando um frame válido é efetivamente extraído e entregue com sucesso.

4. **Correção de Constantes Multicaractere e Overflow:**
   - Em `ServerMediaSubsession.cpp`, a linha `CNAME[maxCNAMElen] = 'SONiX Camera\0';` causava truncamento de constante inteira para 8 bits. Substituído por `strncpy` e terminação nula segura `CNAME[maxCNAMElen] = '\0'`.

5. **Proteção de Buffers (Eliminação de `strcpy` inseguro):**
   - Em `main.cpp`, substituição de chamadas `strcpy` por `strncpy` com garantia de terminação nula ao copiar caminhos de dispositivos (`m2m->codec_dev`) e nomes de arquivo.

6. **Eliminação Completa de Warnings do Compilador:**
   - Resolvidos warnings de comparações com sinais diferentes (`signed/unsigned`), ponteiros convertidos para `int`, labels não utilizadas (`finally:`), variáveis não referenciadas e `return NULL` em funções de retorno inteiro.
   - O projeto agora compila com **ZERO WARNINGS** em modo otimizado `-O2`.
