#!/usr/bin/env bash
# ==============================================================================
# build.sh - Compilação Limpa e Isolada do snx_rtsp_server para Xiaomi XiaoFang
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

# Diretório isolado para toda a sujeira da compilação
BUILD_DIR="$SCRIPT_DIR/build"
BUILD_OBJS="$BUILD_DIR/objs"
BUILD_LIVE="$BUILD_DIR/live"
OUTPUT_BIN="$BUILD_DIR/snx_rtsp_server"

# Caminhos do Toolchain
DEFAULT_TOOLCHAIN="/tmp/toolchain_arm/armv5-eabi--uclibc--stable-2024.05-1/bin"
TOOLCHAIN="${TOOLCHAIN_PATH:-$DEFAULT_TOOLCHAIN}"

if [ ! -f "$TOOLCHAIN/arm-linux-g++" ]; then
    echo "[-] Erro: Toolchain não encontrado em $TOOLCHAIN"
    echo "    Defina TOOLCHAIN_PATH=/caminho/para/toolchain/bin antes de executar."
    exit 1
fi

export PATH="$TOOLCHAIN:$PATH"
CROSS_COMPILE="arm-linux-"
CXX="${CROSS_COMPILE}g++"
CC="${CROSS_COMPILE}gcc"
STRIP="${CROSS_COMPILE}strip"
PATCHELF="$SCRIPT_DIR/tools/patchelf"

# Garante compatibilidade ABI de 32-bit time_t com o kernel 2.6.35 e uClibc 0.9.33 da câmera
SYSROOT_TYPESIZES="$TOOLCHAIN/../arm-buildroot-linux-uclibcgnueabi/sysroot/usr/include/bits/typesizes.h"
if [ -f "$SYSROOT_TYPESIZES" ] && grep -q "__TIME_T_TYPE.*__S64_TYPE" "$SYSROOT_TYPESIZES"; then
    echo "[*] Configurando ABI de 32-bit time_t no toolchain para compatibilidade perfeita com a câmera..."
    sed -i 's/#define __TIME_T_TYPE\t\t__S64_TYPE/#define __TIME_T_TYPE\t\t__SLONGWORD_TYPE/' "$SYSROOT_TYPESIZES"
    sed -i 's/#define __SUSECONDS_T_TYPE\t__S64_TYPE/#define __SUSECONDS_T_TYPE\t__SLONGWORD_TYPE/' "$SYSROOT_TYPESIZES"
fi

# Bibliotecas de hardware Sonix extraídas da partição 2
RTSP_LIB_DIR="$PROJECT_ROOT/sdcard/partition2_ext2/data/usr/lib/rtsp_lib"
if [ ! -d "$RTSP_LIB_DIR" ]; then
    echo "[-] Erro: Diretório de bibliotecas da Sonix não encontrado em $RTSP_LIB_DIR"
    exit 1
fi

# Cria symlink libasound.so se necessário
if [ ! -e "$RTSP_LIB_DIR/libasound.so" ]; then
    ln -sf libasound.so.2 "$RTSP_LIB_DIR/libasound.so"
fi

echo "===================================================================="
echo "    COMPILAÇÃO DO SNX_RTSP_SERVER (ARMv5TE uClibc) - ISOLAMENTO EM build/"
echo "===================================================================="
echo "[+] Toolchain: $TOOLCHAIN"
echo "[+] Destino da compilação: $BUILD_DIR"
echo "[+] Bibliotecas Sonix: $RTSP_LIB_DIR"

# 1. Preparar pastas de build isoladas
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_OBJS"
mkdir -p "$BUILD_LIVE"

# 2. Compilar LIVE555 em ambiente isolado (copiando código para build/live)
echo ""
echo "[*] [1/4] Compilando LIVE555 Media Server em build/live/ ..."
cp -r "$SCRIPT_DIR/live/"* "$BUILD_LIVE/"
cd "$BUILD_LIVE"
./genMakefiles armlinux > /dev/null
make -j"$(nproc)" > /dev/null 2>&1
cd "$SCRIPT_DIR"

LIVE_LIBS=(
    "$BUILD_LIVE/liveMedia/libliveMedia.a"
    "$BUILD_LIVE/groupsock/libgroupsock.a"
    "$BUILD_LIVE/BasicUsageEnvironment/libBasicUsageEnvironment.a"
    "$BUILD_LIVE/UsageEnvironment/libUsageEnvironment.a"
)

for lib in "${LIVE_LIBS[@]}"; do
    if [ ! -f "$lib" ]; then
        echo "[-] Erro: Falha ao compilar $lib"
        exit 1
    fi
done
echo "[+] LIVE555 compilado com sucesso (4 bibliotecas estáticas geradas)."

# 3. Compilar arquivos de objeto C e C++ do snx_rtsp_server
echo ""
echo "[*] [2/4] Compilando fontes C/C++ em build/objs/ ..."

INC_FLAGS=(
    -I"$SCRIPT_DIR/include"
    -I"$BUILD_LIVE/BasicUsageEnvironment/include"
    -I"$BUILD_LIVE/groupsock/include"
    -I"$BUILD_LIVE/liveMedia/include"
    -I"$BUILD_LIVE/UsageEnvironment/include"
    -I"$SCRIPT_DIR"
)

# Flags rigorosas para compatibilidade com o kernel Linux 2.6.35 e uClibc 0.9.33 da câmera
CXX_FLAGS=(
    -O2 -g -Wall
    -std=gnu++98
    -D_GLIBCXX_USE_CXX11_ABI=0
    -DSOCKLEN_T=socklen_t
    -DNO_SSTREAM=1
    -D_LARGEFILE_SOURCE=1
    -D_FILE_OFFSET_BITS=64
    -DBSD=1
    -DLOCALE_NOT_USED
    -DAUDIO_STREAM=1
)

CPP_SOURCES=(
    AlsaDeviceSource.cpp
    H264_V4l2DeviceSource.cpp
    ServerMediaSubsession.cpp
    V4l2DeviceSource.cpp
    data_buf.cpp
    sn98600_record_audio.cpp
    sn98600_v4l2.cpp
    sn986_play.cpp
    main.cpp
    compat.cpp
)

for src in "${CPP_SOURCES[@]}"; do
    obj="$BUILD_OBJS/${src%.cpp}.o"
    echo "    -> CXX  $src"
    $CXX "${CXX_FLAGS[@]}" "${INC_FLAGS[@]}" -c "$SCRIPT_DIR/$src" -o "$obj"
done

echo "    -> CC   uvc/sonix_xu_ctrls.c"
$CC -O2 -Wall "${INC_FLAGS[@]}" -c "$SCRIPT_DIR/uvc/sonix_xu_ctrls.c" -o "$BUILD_OBJS/sonix_xu_ctrls.o"

# 4. Linkagem final
echo ""
echo "[*] [3/4] Linkando binário final $OUTPUT_BIN ..."

$CXX -o "$OUTPUT_BIN" \
    "$BUILD_OBJS"/*.o \
    "${LIVE_LIBS[@]}" \
    -L"$RTSP_LIB_DIR" \
    -Wl,-rpath,/media/mmcblk0p2/data/usr/lib/rtsp_lib \
    -Wl,--allow-shlib-undefined \
    -lsnx_vc -lsnx_rc -lsnx_isp -lsnx_audio -lasound \
    -static-libstdc++ -static-libgcc \
    -lpthread -lm

# 5. Ajuste de compatibilidade ELF e Strip
echo ""
echo "[*] [4/4] Aplicando patchelf e removendo símbolos de depuração (strip) ..."

if [ -x "$PATCHELF" ]; then
    # Remove dependência sintética ld-uClibc.so.1 introduzida por uClibc-ng mais novo
    "$PATCHELF" --remove-needed ld-uClibc.so.1 "$OUTPUT_BIN" 2>/dev/null || true
fi

cp -f "$OUTPUT_BIN" "$OUTPUT_BIN.unstripped"
$STRIP "$OUTPUT_BIN"

echo ""
echo "===================================================================="
echo "[+] SUCESSO! Executável gerado em:"
echo "    $OUTPUT_BIN"
echo "===================================================================="
ls -lh "$OUTPUT_BIN"
echo ""
echo "[i] Dependências dinâmicas no destino:"
$CROSS_COMPILE"readelf" -d "$OUTPUT_BIN" | grep NEEDED
echo ""
echo "[i] Para testar na câmera:"
echo "    scp $OUTPUT_BIN root@192.168.0.201:/tmp/snx_rtsp_server_teste"
echo "    ssh root@192.168.0.201 /tmp/snx_rtsp_server_teste --help"
