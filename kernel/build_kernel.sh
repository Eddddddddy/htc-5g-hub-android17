#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Run in an ephemeral Linux container on a case-sensitive filesystem.
set -eu
port=$(CDPATH='' cd -- "$(dirname "$0")" && pwd)
inputs=${INPUTS:-/inputs}
out=${OUTPUT:-/out}
jobs=${JOBS:-2}
case "${1:-build}" in build|check) mode=${1:-build};; *) echo 'usage: build_kernel.sh [check|build]' >&2; exit 2;; esac
export LC_ALL=C TZ=UTC KBUILD_BUILD_USER=android KBUILD_BUILD_HOST=builder
export KBUILD_BUILD_TIMESTAMP="${KBUILD_BUILD_TIMESTAMP:-Thu Jan 1 00:00:00 UTC 1970}" KBUILD_BUILD_VERSION=1
if [ "$mode" = build ]; then
    mkdir -p "$out"
    [ -w "$out" ] || { echo "Output directory must be writable" >&2; exit 1; }
    out=$(cd "$out" && pwd -P)
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
src="$work/src"
obj="$work/obj"
dtc="$work/dtc"
mkdir "$src" "$obj" "$dtc"
verify() { printf '%s  %s\n' "$1" "$2" | sha256sum -c -; }
verify d95d959f8352ff9e7834c35b0e3907f0fb99832a103a87359ba30d9392c957e7 "$inputs/htc.tar.gz"
verify 92d8ca769805ae1f176204230438fe52808f4e1c7944053c9eec0e649b237539 "$inputs/dtc-1.7.2.tar.xz"
tar -xzf "$inputs/htc.tar.gz" -C "$src" --strip-components=1 --no-same-owner
tar -xJf "$inputs/dtc-1.7.2.tar.xz" -C "$dtc" --strip-components=1 --no-same-owner
cd "$src"
grep -q '^SUBLEVEL = 83$' Makefile
for name in 0001-htc-step84.patch \
    0002-build-fix.patch \
    0003-erofs-backport.patch \
    0004-linux-5.15-lz4.patch \
    0005-erofs-big-pcluster.patch \
    0006-dm-verity-exact-prefetch-v2.patch \
    0007-rtx-defconfig.patch \
    0008-max31760-quiet-log.patch \
    0009-hsphy-resume-power-fix.patch \
    0010-cfg80211-bss-boottime-fix.patch; do
    p="$port/$name"
    echo "Applying ${p##*/}"
    patch -s -p1 --batch --forward --fuzz=0 < "$p"
done
grep -q '^SUBLEVEL = 84$' Makefile
verify 145d6abcfc755879d1e27d95c380d9ac17a84d99bfc6ee18026e680e747caac2 lib/lz4/lz4_decompress.c
verify 00c38896c106acda9e74ad35b72b26d16cf546e8bc57f2f24443b8387e95f475 fs/erofs/decompressor.c
verify fc094a1df0751e2fff013b85129564c408f221b2d83b444dc1ecc77ba543ed6e drivers/misc/max31760.c
verify c757e4bf78ad14c8b22525e89efb23bae7466ed78c0cafd9da89e53be6aca6dc drivers/usb/phy/phy-msm-snps-hs.c
verify 655a134d8b65d8f4bc8a47a98f60027f59b22431aecc5ddb49a237c88a95a0aa net/wireless/scan.c
make -s -C "$dtc" -j"$jobs" NO_YAML=1 NO_PYTHON=1 NO_VALGRIND=1 dtc
"$dtc/dtc" --version
kmake() {
    make -s -j"$jobs" O="$obj" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- \
        CROSS_COMPILE_ARM32=arm-linux-gnueabihf- REAL_CC=clang-6.0 \
        CLANG_TRIPLE=aarch64-linux-gnu- DTC_EXT="$dtc/dtc" CONFIG_BUILD_ARM64_DT_OVERLAY=y "$@"
}
kmake vendor/sm8150-perf_defconfig
kmake olddefconfig
for symbol in BPF_JIT BPF_SYSCALL CGROUP_BPF NET_CLS_BPF NET_ACT_BPF NET_CLS_ACT NET_SCH_INGRESS \
    MODVERSIONS MODULE_SIG EROFS_FS EROFS_FS_ZIP LZ4_DECOMPRESS DM_VERITY; do
    grep -qx "CONFIG_${symbol}=y" "$obj/.config" || { echo "Missing $symbol" >&2; exit 1; }
done
grep -qx '# CONFIG_BPF_JIT_ALWAYS_ON is not set' "$obj/.config"
verify 2cf257b70973590408bdac02361639c55e59f0ad9fdea2d62fc83af04c4f0902 "$obj/.config"
[ "$mode" = check ] && exit 0
kmake Image.lz4-dtb
kmake modules
verify 29139fe80f8d3afb1fb674147c9f8cc5068cb81d61dc5ba21fd4ae7e265784be "$obj/Module.symvers"
cp "$obj/arch/arm64/boot/Image" "$obj/arch/arm64/boot/Image.lz4-dtb" \
   "$obj/Module.symvers" "$obj/.config" "$obj/include/config/kernel.release" "$out/"
(cd "$out" && sha256sum Image Image.lz4-dtb Module.symvers .config kernel.release)
