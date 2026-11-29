#!/usr/bin/env bash
# ==============================================================================
# build.sh - Clean, Isolated snx_rtsp_server Compilation for Xiaomi XiaoFang
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"

# Isolated directory for intermediate compilation objects
BUILD_DIR="$SCRIPT_DIR/build"
BUILD_OBJS="$BUILD_DIR/objs"
BUILD_LIVE="$BUILD_DIR/live"
BUILD_COMPAT_INC="$BUILD_DIR/compat_inc"
OUTPUT_BIN="$BUILD_DIR/snx_rtsp_server"

# Toolchain paths
DEFAULT_TOOLCHAIN="$HOME/.toolchains/armv5-eabi--uclibc--stable-2024.05-1/bin"
TOOLCHAIN="${TOOLCHAIN_PATH:-$DEFAULT_TOOLCHAIN}"

if [ ! -f "$TOOLCHAIN/arm-linux-g++" ]; then
    echo "[-] Error: Toolchain not found at $TOOLCHAIN"
    echo "    Set TOOLCHAIN_PATH=/path/to/toolchain/bin before running."
    exit 1
fi

export PATH="$TOOLCHAIN:$PATH"
CROSS_COMPILE="arm-linux-"
CXX="${CROSS_COMPILE}g++"
CC="${CROSS_COMPILE}gcc"
STRIP="${CROSS_COMPILE}strip"
# patchelf: honor $PATCHELF, then a system install, then the vendored copy
PATCHELF="${PATCHELF:-$(command -v patchelf 2>/dev/null || echo "$SCRIPT_DIR/tools/patchelf")}"

# Sysroot header source for private 32-bit time_t ABI override (BUG-004:
# never mutate the shared toolchain sysroot in place).
SYSROOT_TYPESIZES="$TOOLCHAIN/../arm-buildroot-linux-uclibcgnueabi/sysroot/usr/include/bits/typesizes.h"

# Proprietary Sonix hardware libraries from rootfs overlay
RTSP_LIB_DIR="$PROJECT_ROOT/custom_os/rootfs_overlay/usr/lib"
if [ ! -d "$RTSP_LIB_DIR" ]; then
    echo "[-] Error: Sonix library directory not found at $RTSP_LIB_DIR"
    exit 1
fi

# Create libasound.so symlink if necessary
if [ ! -e "$RTSP_LIB_DIR/libasound.so" ]; then
    ln -sf libasound.so.2 "$RTSP_LIB_DIR/libasound.so"
fi

echo "===================================================================="
echo "    COMPILING SNX_RTSP_SERVER (ARMv5TE uClibc) - ISOLATED IN build/"
echo "===================================================================="
echo "[+] Toolchain: $TOOLCHAIN"
echo "[+] Build destination: $BUILD_DIR"
echo "[+] Sonix libraries: $RTSP_LIB_DIR"

# 1. Prepare isolated build folders
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_OBJS"
mkdir -p "$BUILD_LIVE"

# Create private 32-bit time_t ABI override inside build/ (Linux 2.6.35 / uClibc 0.9.33)
COMPAT_INC_FLAG=""
if [ -f "$SYSROOT_TYPESIZES" ]; then
    mkdir -p "$BUILD_COMPAT_INC/bits"
    sed -e 's/#define __TIME_T_TYPE[[:space:]]\+__S64_TYPE/#define __TIME_T_TYPE\t\t__SLONGWORD_TYPE/' \
        -e 's/#define __SUSECONDS_T_TYPE[[:space:]]\+__S64_TYPE/#define __SUSECONDS_T_TYPE\t__SLONGWORD_TYPE/' \
        "$SYSROOT_TYPESIZES" > "$BUILD_COMPAT_INC/bits/typesizes.h"
    COMPAT_INC_FLAG="-I$BUILD_COMPAT_INC"
fi

# 2. Build LIVE555 in isolated build environment
echo ""
echo "[*] [1/4] Compiling LIVE555 Media Server in build/live/ ..."
cp -r "$SCRIPT_DIR/live/"* "$BUILD_LIVE/"
if [ -n "$COMPAT_INC_FLAG" ]; then
    sed -i "s|^COMPILE_OPTS =|COMPILE_OPTS = $COMPAT_INC_FLAG |" "$BUILD_LIVE/config.armlinux"
fi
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
        echo "[-] Error: Failed to build $lib"
        exit 1
    fi
done
echo "[+] LIVE555 successfully compiled (4 static libraries generated)."

# 3. Compile C/C++ object files
echo ""
echo "[*] [2/4] Compiling C/C++ sources in build/objs/ ..."

INC_FLAGS=(
    ${COMPAT_INC_FLAG:+"$COMPAT_INC_FLAG"}
    -I"$SCRIPT_DIR/include"
    -I"$BUILD_LIVE/BasicUsageEnvironment/include"
    -I"$BUILD_LIVE/groupsock/include"
    -I"$BUILD_LIVE/liveMedia/include"
    -I"$BUILD_LIVE/UsageEnvironment/include"
    -I"$SCRIPT_DIR"
)

# Strict compilation flags for Linux 2.6.35 and uClibc 0.9.33 runtime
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
    ClientLimitRTSPServer.cpp
    compat.cpp
)

for src in "${CPP_SOURCES[@]}"; do
    obj="$BUILD_OBJS/${src%.cpp}.o"
    echo "    -> CXX  $src"
    $CXX "${CXX_FLAGS[@]}" "${INC_FLAGS[@]}" -c "$SCRIPT_DIR/$src" -o "$obj"
done

echo "    -> CC   uvc/sonix_xu_ctrls.c"
$CC -O2 -Wall "${INC_FLAGS[@]}" -c "$SCRIPT_DIR/uvc/sonix_xu_ctrls.c" -o "$BUILD_OBJS/sonix_xu_ctrls.o"

# 4. Final binary linkage
echo ""
echo "[*] [3/4] Linking target binary $OUTPUT_BIN ..."

$CXX -o "$OUTPUT_BIN" \
    "$BUILD_OBJS"/*.o \
    "${LIVE_LIBS[@]}" \
    -L"$RTSP_LIB_DIR" \
    -Wl,--allow-shlib-undefined \
    -lsnx_vc -lsnx_rc -lsnx_isp -lsnx_audio -lasound \
    -static-libstdc++ -static-libgcc \
    -lpthread -lm

# 5. ELF compatibility adjustment and symbol stripping
echo ""
echo "[*] [4/4] Applying patchelf and stripping symbols ..."

# Strip synthetic ld-uClibc.so.1 dependency introduced by newer uClibc-ng wrappers.
# The camera only ships ld-uClibc.so.0, so a binary that still lists .so.1
# fails to start ("can't load library 'ld-uClibc.so.1'"). Fail the build
# loudly instead of reporting SUCCESS with an unusable binary.
if readelf -d "$OUTPUT_BIN" | grep -q "ld-uClibc.so.1"; then
    if ! "$PATCHELF" --remove-needed ld-uClibc.so.1 "$OUTPUT_BIN" 2>/dev/null; then
        # ELF binaries cannot be executed straight from some mounts (e.g. an
        # NTFS partition via ntfs3: execve fails and the process gets SIGSEGV).
        # Retry from a temporary copy on a native filesystem.
        PATCHELF_TMP="$(mktemp -d)"
        cp "$PATCHELF" "$PATCHELF_TMP/patchelf" && chmod 755 "$PATCHELF_TMP/patchelf"
        if ! "$PATCHELF_TMP/patchelf" --remove-needed ld-uClibc.so.1 "$OUTPUT_BIN"; then
            rm -rf "$PATCHELF_TMP"
            echo "[-] Error: patchelf failed ($PATCHELF)."
            echo "    Set PATCHELF=/path/to/a/working/patchelf (e.g. from 'pip install patchelf')."
            exit 1
        fi
        rm -rf "$PATCHELF_TMP"
    fi
    if readelf -d "$OUTPUT_BIN" | grep -q "ld-uClibc.so.1"; then
        echo "[-] Error: ld-uClibc.so.1 is still listed as NEEDED after patchelf."
        exit 1
    fi
fi

cp -f "$OUTPUT_BIN" "$OUTPUT_BIN.unstripped"
$STRIP "$OUTPUT_BIN"

echo ""
echo "===================================================================="
echo "[+] SUCCESS! Binary generated at:"
echo "    $OUTPUT_BIN"
echo "===================================================================="
ls -lh "$OUTPUT_BIN"
echo ""
echo "[i] Dynamic library dependencies on target:"
$CROSS_COMPILE"readelf" -d "$OUTPUT_BIN" | grep NEEDED
echo ""
echo "[i] To test on target camera:"
echo "    scp $OUTPUT_BIN root@<CAMERA_IP>:/tmp/snx_rtsp_server_test"
echo "    ssh root@<CAMERA_IP> /tmp/snx_rtsp_server_test --help"
