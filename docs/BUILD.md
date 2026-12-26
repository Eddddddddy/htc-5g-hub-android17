# Build a private slot-A image

Use a Linux host or a macOS host with Linux containers. Run commands from the repository root. Everything here is offline with respect to the phone. Obtain your own authorized, matching inputs before starting. Keep them and all outputs outside Git. The build reconstructs the port's behavior. Kernel signing keys, tool versions, header inputs and ramdisk changes can change the final digest.

## 1. Prepare the workspace

Install Docker, Python 3.10+, GNU or BSD cpio, the LZ4 CLI and e2fsprogs (`debugfs` on PATH). Use Android NDK r30 (reference 30.0.16248370), a host `hidl-gen` and the platform headers described below. Budget several GiB for kernel compilation on a case-sensitive filesystem.

```sh
export PRIVATE="$(cd .. && pwd)/rtx-private"
export INPUT="$PRIVATE/input" OUT="$PRIVATE/output"
mkdir -p "$INPUT/kernel" "$OUT/kernel" "$OUT/lib64" "$OUT/bridge"
python3 -B scripts/test_offline.py -v
```

Use this private layout. Files can be renamed through the CLI except for the two kernel archive names inside the input mount.

| Relative to `$INPUT` | Source and checks |
|---|---|
| `kernel/htc.tar.gz` | HTC-published Linux 4.14.83 kernel source for the Hub, with one enclosing directory |
| `kernel/dtc-1.7.2.tar.xz` | Device Tree Compiler 1.7.2 source tarball |
| `system.img` | Raw ext4 system-as-root GSI. The reference archive was `lineage-24.0-20261210-UNOFFICIAL-EXT4-arm64_buN4.img.xz` |
| `vendor.img` | Your matching raw ext4 vendor image. Alternatively use an extracted directory with `etc/` or supply just the original mixer file |
| `boot-template.img` | A known-working, compatible **htc_rtx** A-slot Android boot v1 image with both appended HTC device trees and a working command line for this setup |
| `busybox` | A locally built static ARM64 BusyBox, with the applets below |

Use a raw, decompressed ext4 file. For the reference XZ archive, decompress into a new private file with `xz -dc "$INPUT/lineage-24.0-20261210-UNOFFICIAL-EXT4-arm64_buN4.img.xz" > "$INPUT/system.img"`. The reference compressed archive SHA-256 is `ba4dceea7c5275c2bb3769bb171f6c3a5df676f22de19a9c0a75bc14b168b02b`. Sparse Android containers must first be converted to raw data in a separate file with `simg2img`.

The template supplies only the v1 header fields and unmodified appended DTBs. Its original kernel code and ramdisk are discarded. Requirements are 4096-byte pages, 1648-byte header, no second stage or recovery DTBO, a single short command line and two consecutive unpadded DTBs. The code checks layout. Verify board compatibility independently. **Stop if the only available template is an unverified stock image or comes from another device.** Keep your restore image separate and unchanged.

## 2. Kernel

The script pins both input archives by SHA-256. Repacking an archive changes its digest. Compare these before building.

| Input | SHA-256 |
|---|---|
| HTC source | `d95d959f8352ff9e7834c35b0e3907f0fb99832a103a87359ba30d9392c957e7` |
| DTC source | `92d8ca769805ae1f176204230438fe52808f4e1c7944053c9eec0e649b237539` |

```sh
docker build -t rtx-kernel:4.14.84 kernel
docker run --rm --network none \
  -v "$INPUT/kernel:/inputs:ro" rtx-kernel:4.14.84 check
docker run --rm --network none -e JOBS=2 \
  -v "$INPUT/kernel:/inputs:ro" -v "$OUT/kernel:/out" rtx-kernel:4.14.84 build
```

The Dockerfile uses Ubuntu 18.04 for the original Clang 6.0 and GCC 7 environment. Image preparation requires a package mirror serving those versions. Keep this older toolchain isolated. For an existing equivalent build container, mount `kernel/` read-only at `/port` and invoke `sh /port/build_kernel.sh build` with the same input and writable output mounts. `INPUTS` and `OUTPUT` override those container paths. Never unpack the kernel tree onto a case-insensitive host bind mount.

All ten patches (0001–0010) apply in order with zero fuzz. They step to 4.14.84, fix the MSM GSI build, add EROFS, update LZ4, fix big-pcluster reads, bound dm-verity prefetch and adapt `vendor/sm8150-perf_defconfig`. The last three quiet the MAX31760 log, restore USB HS PHY power and correct cfg80211 scan timestamps. The build checks the three resulting source hashes before compiling DTC. `check` runs through `olddefconfig`. `build` also builds `Image.lz4-dtb` and modules and checks the exported symbol table. A failed check stops the build. Do not use stale output from an earlier run.

| Expected output | SHA-256 |
|---|---|
| `.config` | `2cf257b70973590408bdac02361639c55e59f0ad9fdea2d62fc83af04c4f0902` |
| `Module.symvers` | `29139fe80f8d3afb1fb674147c9f8cc5068cb81d61dc5ba21fd4ae7e265784be` |

Use the **raw** `$OUT/kernel/Image` for step 5. The build also exports the combined kernel, `.config`, `Module.symvers` and `kernel.release`. Compare the release with `4.14.84-perf`. No module installation is needed.

## 3. Build the ARM64 audio bridge

Extract just the link-time dependencies from your own GSI. This example reads ext4 without mounting it. For an extracted tree set `SYS_LIB64` directly to its `system/lib64` directory and skip the loop.

```sh
export SYS_LIB64="$OUT/lib64" BRIDGE_OUT="$OUT/bridge"
for lib in android.hardware.audio@4.0 android.hardware.audio.common@4.0 \
  android.hardware.audio.effect@4.0 android.hardware.audio@5.0 \
  android.hardware.audio.common@5.0 android.hardware.audio.effect@5.0 \
  libhidlbase libhidltransport libhwbinder libfmq libutils liblog libbase libcutils libc++; do
  debugfs -R "cat /system/lib64/$lib.so" "$INPUT/system.img" > "$SYS_LIB64/$lib.so" || exit 1
  test -s "$SYS_LIB64/$lib.so" || exit 1
done
```

Prepare two sets of development inputs from public Android sources. A host with the Android build environment already set up can build the generator with `m hidl-gen`. To obtain just the HAL definitions in a new private directory, use the following commands.

```sh
mkdir -p "$PRIVATE/android10/hardware" "$PRIVATE/android10/system"
git clone --depth 1 --branch android10-release https://android.googlesource.com/platform/hardware/interfaces "$PRIVATE/android10/hardware/interfaces"
git clone --depth 1 --branch android10-release https://android.googlesource.com/platform/system/libhidl "$PRIVATE/android10/system/libhidl"
```

- Use AOSP `hardware/interfaces` and `system/libhidl/transport` from `android10-release` for the audio, common and effect HAL definitions (4.0 and 5.0), HIDL base 1.0, manager 1.0/1.1 and safe_union 1.0. Keep the directory layout, including all callback HALs. The host generator is available in an Android build environment as `hidl-gen` or under `prebuilts/build-tools/linux-x86/bin` with its host libraries. Use a host-compatible build.
- Use the platform's C++ headers for libhidl, hwbinder, FMQ, libutils, libcutils, libsystem, libbase and liblog. The NDK alone lacks these internal interfaces. `AOSP_ROOT` selects a matching source checkout. For staged headers use `PLATFORM_HEADERS` instead, containing `hidl/`, `hwbinder/`, `fmq/`, `utils/`, `cutils/`, `android-base/` and `log/`. Include `system/thread_defs.h` there or set `SYSTEM_HEADERS` to its include root.

Example paths below refer to the private workspace. Set them to your local source and tool installations.

```sh
export ANDROID_NDK_HOME="$PRIVATE/ndk"
export AOSP_ROOT="$PRIVATE/platform"
export HIDL_GEN="$PRIVATE/host/bin/hidl-gen"
export HARDWARE_INTERFACES="$PRIVATE/android10/hardware/interfaces"
export HIDL_TRANSPORT="$PRIVATE/android10/system/libhidl/transport"
sh audio-bridge/build_bridge.sh
```

The script generates C++ headers in temporary storage. For the mixed reference workflow, set `GEN_HEADERS_4` to an existing include root generated from LineageOS `lineage-20.0` audio 4.0 packages. In this mode the script regenerates HIDL base, manager, safe_union and audio 5.0 only. To use entirely pregenerated headers, set `GEN_HEADERS` to their include root and optionally `GEN_HEADERS_4` for a split tree. Both roots contain `android/hardware/audio/`. `EXTRA_LIB64` can provide a second private link directory.

The compiler targets Android API 35, ARM64 PIE, C++17. A temporary libc++ configuration selects the platform `std::__1` namespace. The linker uses the GSI's libc++ and HIDL libraries. Do not package those libraries. The expected executable is `$BRIDGE_OUT/rtx_audio_hal_5_bridge`.

## Optional companion builds

Use Bash, Python 3, JDK 21, Android SDK Platform 37, Build Tools 37.0.0, OpenSSL and zip. Set `ANDROID_HOME` and `JAVA_HOME` to local installations. These commands need no network or device. The first build creates separate private keys in `$HOME/.android/rtx-volume-tile`, `$HOME/.android/rtx-battery-guard` and `$HOME/.android/rtx-wifi-region`. Override these with `RTX_KEY_DIR`, `RTX_BATTERY_KEY_DIR` and `RTX_WIFI_KEY_DIR` respectively. Keep both the store and password outside the checkout and reuse the same identity for upgrades.

```sh
export PATH="$JAVA_HOME/bin:$ANDROID_HOME/build-tools/37.0.0:$PATH"
export RTX_APP_OUT="$OUT/apps"
apps/rtx-volume-tile/build.sh
apps/rtx-battery-guard/build.sh
apps/rtx-battery-guard/verify.sh
(cd apps/rtx-wifi-region && ./build.sh && ./verify.sh)
```

The volume build runs the icon tests. All three builds check alignment and signing. Battery Guard verification also tests the charge state parser, translations, Settings metadata and DEX. RtxWifiRegion verification checks both Network & internet entries, the Wi-Fi daemon contract, six connectivity settings, custom URL validation and the local signing certificate. Volume Tile is installed separately. Never pass it to the boot builder.

## 4. Prepare BusyBox and check the overlays

In a separate clean BusyBox source tree, use an ARM64 Linux cross-toolchain with static libc. The following example uses a standard GNU cross-toolchain.

```sh
(
  set -e
  cd "$PRIVATE/busybox-src"
  export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
  make defconfig
  sed 's/^# CONFIG_STATIC is not set$/CONFIG_STATIC=y/' .config > .config.new
  mv .config.new .config
  grep -qx CONFIG_STATIC=y .config
  make -j2
  install -m 0755 busybox "$INPUT/busybox"
)
```

Check `busybox.links` or your BusyBox configuration for `sh`, `mount` with bind support, `mknod`, `mkdir`, `cat`, `cp`, `chmod`, `sleep`, `umount` with lazy detach, `switch_root` and `readlink`. The packer checks architecture and static linking. It cannot test individual applets.

```sh
python3 -B scripts/build_boot_img.py --check-overlays \
  --gsi "$INPUT/system.img" --vendor "$INPUT/vendor.img"
```

The two APK options are independent. With neither, the original app directory stays in place. Both grants and the region daemon are omitted. The zRAM, charging and WiGig policies still run. Keep only the flags you need, using the same flags for the check and final packaging.

- `--battery-guard-apk` adds **Settings → Battery → Battery Charge Protection**.
- `--wifi-region-apk` adds **Settings → Network & internet → Wi-Fi Region Code** and **Network Connectivity Check**, plus the v12 daemon and permission grant.

```sh
python3 -B scripts/build_boot_img.py --check-overlays \
  --gsi "$INPUT/system.img" --vendor "$INPUT/vendor.img" \
  --battery-guard-apk "$RTX_APP_OUT/RtxBatteryGuard.apk" \
  --wifi-region-apk "$RTX_APP_OUT/RtxWifiRegion.apk"
```

Use only trusted builds from outside the checkout. The builder verifies the supplied bytes with `apksigner` and checks the expected package and sole permission with `aapt2`. A valid signature alone does not establish authorship. The selected APKs must fit together in a 4 MiB tmpfs, rounded up separately to 4 KiB pages. The original `system/system_ext/app/` must be a real directory without symlinks or conflicting selected app names. Each original child is rebound once. The Wi-Fi APK appears at `/system/system_ext/app/RtxWifiRegion/RtxWifiRegion.apk`.

**中文构建说明**　两个 APK 参数可以单独传入，也可同时传入。检查和封装请使用相同选项。省略网络应用会同时省略地区守护及对应授权服务。两个参数都省略时不覆盖应用目录，默认充电策略仍然有效。音量磁贴单独安装。

This reads `system/etc/init/hw/init.rc`, both property files and the framework manifest. The builder inserts actions at checked anchors, adds the two factory declarations and modifies the properties in memory. It reads `system/apex/com.android.bt.capex` → `original_apex` → `apex_payload.img` → `lib64/libbluetooth_jni.so`. A private temporary directory holds the inner ext4 payload only while it is read. The mixer comes from `etc/mixer_paths_tavil_xb.xml` inside the vendor input.

For extracted inputs, `--gsi` accepts the parent of `system/`. Replace `--vendor` with `--mixer "$INPUT/mixer_paths_tavil_xb.xml"` for an original file. Use `--bt "$INPUT/libbluetooth_jni.so"` for a previously extracted clean library. Alternative inputs must pass the same checks. The two standalone patch tools take a source and **new external destination**. No original is overwritten.

## 5. Assemble and verify

This example includes both apps. Omit either or both APK lines to match your overlay check.

```sh
python3 -B scripts/build_boot_img.py \
  --gsi "$INPUT/system.img" --vendor "$INPUT/vendor.img" \
  --battery-guard-apk "$RTX_APP_OUT/RtxBatteryGuard.apk" \
  --wifi-region-apk "$RTX_APP_OUT/RtxWifiRegion.apk" \
  --boot-template "$INPUT/boot-template.img" --kernel "$OUT/kernel/Image" \
  --busybox "$INPUT/busybox" --bridge "$BRIDGE_OUT/rtx_audio_hal_5_bridge" \
  --gain 8 --output "$OUT/boot_a.img"
shasum -a 256 "$OUT/boot_a.img"
```

Use the same flags in both overlay checks and packaging. `--gain` accepts 0, 4 or 8 dB above stock. `--keep-dsu-ui` leaves the user package alone. `--repair-empty-data` opts into the persistent, one-time empty-directory repair only on systems known to need it. Read [the risks](KNOWN_ISSUES.md) first.

The packer changes the single `skip_initramfs` parameter name in the private raw kernel copy to `want_initramfs` so that the early ramdisk runs. It performs an LZ4 round trip, appends the two unmodified template DTBs, creates a root-owned gzip/newc ramdisk and computes the v1 boot ID with page padding. It refuses existing destinations, files inside this checkout and images over 96 MiB. Independently check your actual partition capacity, template compatibility, output hash and backup before [considering a write](FLASHING.md). No flashing occurs during these steps.
