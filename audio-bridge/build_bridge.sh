#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
set -eu
here=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
: "${ANDROID_NDK_HOME:?set ANDROID_NDK_HOME to the NDK r30 root}"
: "${SYS_LIB64:?set SYS_LIB64 to the extracted GSI system/lib64 directory}"
: "${BRIDGE_OUT:?choose a private output directory outside the repository}"
case $(uname -s) in
    Darwin) host=darwin-x86_64 ;;
    Linux) host=linux-x86_64 ;;
    *) echo "Unsupported NDK host" >&2; exit 2 ;;
esac
llvm="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/${NDK_HOST_TAG:-$host}"
cxx="$llvm/bin/aarch64-linux-android35-clang++"
mkdir -p "$BRIDGE_OUT"
out=$(cd "$BRIDGE_OUT" && pwd -P)
case "$out/" in "$(cd "$here/.." && pwd -P)/"*) echo 'Use an external output directory' >&2; exit 2;; esac
stage=$(mktemp -d "$out/headers.XXXXXXXX")
trap 'rm -rf "$stage"' EXIT
mkdir -p "$stage/system"
# libc++ exported by Android platform libraries uses std::__1.
config="$llvm/sysroot/usr/include/c++/v1/__config_site"
sed 's/^#define _LIBCPP_ABI_NAMESPACE __ndk1$/#define _LIBCPP_ABI_NAMESPACE __1/' "$config" > "$stage/__config_site"
grep -qx '#define _LIBCPP_ABI_NAMESPACE __1' "$stage/__config_site"
# ThreadDefs.h only needs the display priority from graphics.h.
printf '#pragma once\n#define HAL_PRIORITY_URGENT_DISPLAY (-8)\n' > "$stage/system/graphics.h"
if [ -n "${GEN_HEADERS:-}" ]; then
    gen=$GEN_HEADERS
else
    : "${HARDWARE_INTERFACES:?root containing audio/4.0 and audio/5.0}"
    : "${HIDL_TRANSPORT:?libhidl transport root containing base and manager}"
    gen="$stage/gen"
    mkdir -p "$gen"
    for package in android.hidl.base@1.0 android.hidl.manager@1.0 android.hidl.manager@1.1 \
        android.hidl.safe_union@1.0 \
        android.hardware.audio.common@4.0 android.hardware.audio@4.0 android.hardware.audio.effect@4.0 \
        android.hardware.audio.common@5.0 android.hardware.audio@5.0 android.hardware.audio.effect@5.0; do
        case "$package" in *@4.0) [ -z "${GEN_HEADERS_4:-}" ] || continue;; esac
        "${HIDL_GEN:-hidl-gen}" -L c++-headers -o "$gen" \
            -r "android.hardware:$HARDWARE_INTERFACES" -r "android.hidl:$HIDL_TRANSPORT" "$package"
    done
fi
set -- -I"$here/src" -I"$stage" -isystem "$gen" -isystem "${GEN_HEADERS_4:-$gen}"
if [ -n "${PLATFORM_HEADERS:-}" ]; then
    set -- "$@" -isystem "$PLATFORM_HEADERS" -isystem "${SYSTEM_HEADERS:-$PLATFORM_HEADERS}"
else
    : "${AOSP_ROOT:?set AOSP_ROOT or supply a curated PLATFORM_HEADERS directory}"
    for inc in system/libhidl/base/include system/libhidl/transport/include \
        system/libhwbinder/include system/libfmq/base system/libfmq/include \
        system/core/libutils/include system/core/libcutils/include system/core/libsystem/include \
        system/core/base/include system/libbase/include system/core/liblog/include system/logging/liblog/include \
        frameworks/native/libs/binder/include; do
        set -- "$@" -isystem "$AOSP_ROOT/$inc"
    done
fi
"$cxx" -std=c++17 -O2 -fPIE -fno-rtti -fno-exceptions -DPAGE_SIZE=4096 \
    "$@" -c "$here/src/rtx_audio_bridge.cpp" -o "$stage/bridge.o"
set -- -L"$SYS_LIB64" -L"${EXTRA_LIB64:-$SYS_LIB64}"
for lib in android.hardware.audio@4.0 android.hardware.audio.common@4.0 android.hardware.audio.effect@4.0 \
    android.hardware.audio@5.0 android.hardware.audio.common@5.0 android.hardware.audio.effect@5.0 \
    libhidlbase libhidltransport libhwbinder libfmq libutils liblog libbase libcutils libc++; do
    if [ ! -f "$SYS_LIB64/$lib.so" ] && [ ! -f "${EXTRA_LIB64:-$SYS_LIB64}/$lib.so" ]; then
        echo "Missing GSI library $lib.so" >&2; exit 1
    fi
    set -- "$@" "-l:$lib.so"
done
exe=rtx_audio_hal_5_bridge
"$cxx" -fPIE -pie -nostdlib++ "$stage/bridge.o" -o "$stage/$exe" \
    -Wl,--no-as-needed "$@" -Wl,--as-needed -ldl -lm
if "$llvm/bin/llvm-readelf" --dyn-syms --wide "$stage/$exe" | grep -q '__ndk1'; then
    echo 'Unexpected NDK C++ ABI' >&2; exit 1
fi
mv "$stage/$exe" "$out/$exe"
echo "Built $out/$exe"
