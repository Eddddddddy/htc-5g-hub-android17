# HTC 5G Hub · Android 17 · v2.1.0

[简体中文](README.zh-CN.md) · [Build](docs/BUILD.md) · [Flash and restore](docs/FLASHING.md) · [Architecture](docs/ARCHITECTURE.md) · [Known issues](docs/KNOWN_ISSUES.md)

An unofficial, source-only port for **HTC 5G Hub (`htc_rtx`), slot A**. It combines a Linux 4.14.84-perf kernel, an Android 17 LineageOS 24.0 GSI and the existing Android 9 vendor stack. The reference was an ARM64 EXT4 build (`CP2A.260605.016`), board revision 2, with SELinux **Permissive**.

**Start with an already compatible GSI on `system_a`, a matching vendor installation and a tested recovery path.** This project builds a private `boot_a` image. It provides no firmware, GSI, device binaries or stock configuration dumps. It cannot convert an arbitrary stock installation. Keep a known-good slot-A boot backup and its SHA-256 off the device.

## New in v2.1.0

Build [RtxWifiRegion 1.1.0](apps/rtx-wifi-region/) with `(cd apps/rtx-wifi-region && ./build.sh && ./verify.sh)`. Pass `--wifi-region-apk` to the [boot builder](docs/BUILD.md#optional-companion-builds) for two native pages in **Settings → Network & internet**.

- **Wi-Fi Region Code** defaults to `AUTO`, leaving region selection to Android. Select CN, US, JP, GB, DE, HK, TW, SG or another valid ISO alpha-2 code for your location. The v12 daemon reapplies the selection after reboot or Wi-Fi restart. Channels 12 and 13 become available for 2.4 GHz scanning where local rules and the driver permit them.
- **Network Connectivity Check** changes Android 17 `captive_portal_*` settings. A reachable probe can clear a false “No internet” warning when the default endpoint times out. Choose system defaults, Xiaomi, Huawei, Google CN, custom HTTP/HTTPS endpoints or disable checks. Toggle Wi-Fi after saving. The app sends no requests.

## Existing features

- **Memory.** After boot, zRAM grows to 2.5 GiB with LZ4 when memory permits. The charge service also corrects drift from `vm.swappiness=120`.
- **Plugged-in use.** At 70% the HTC driver stops battery charging and keeps external power connected. Charging resumes at 65%. Full-charge maintenance defaults to every 14 days. The optional [Battery Guard](apps/rtx-battery-guard/) page in **Settings → Battery** can request or cancel a cycle. Limiting time at full charge cannot guarantee against swelling.
- **Cooling.** The physical fan started automatically above 4,000 RPM under load. Patch 0008 moves only the ten-second fan-off message to debug level.
- **Connectivity.** Patch 0010 timestamps Wi-Fi results on `CLOCK_BOOTTIME` across suspend. Patch 0009 restores USB-C HS PHY power before clocks on resume. Repeated display hot-plug testing remains open.
- **Volume.** The standalone [Volume Tile](apps/rtx-volume-tile/) opens the native media slider without changing the level. The reference APK was about 12.5 KiB from 81 lines of Java.

Only source is included. All three apps build offline with a local SDK. The Wi-Fi and Battery Guard APKs are independently optional. Omitting both skips the app overlay and preserves the charge policy.

## Hardware status

Device results come from earlier builds through v12. The v2.1.0 source integration was checked offline. Audio evidence comes from v6 and v7.

| Area | Reference result | Limits |
|---|---|---|
| Boot, launcher, storage | Android 17 boots, ADB available, MediaProvider running | Existing data policy matters |
| Display and GPU | 1280 × 720 landscape, 60 Hz, Adreno 640, GLES 3.2 | No long-duration benchmark |
| USB-C / DisplayPort | DP Alt Mode produced a 4K picture | v11 built and cold-booted. Repeated display-to-host reconnection awaits retesting |
| Wi-Fi | Scans and 5 GHz connectivity reported after wake. v11 retained 20/20 results after boot. The v12 CN test found a channel 13 access point | No extended suspend stress test. Hotspot unverified |
| Bluetooth | Enable, disable and discovery work | Pairing, A2DP and SCO audio untested |
| Speaker and built-in mic | Playback and capture confirmed through the bridge | Adjustable input gain, no dedicated volume keys |
| AudioFX and USB audio | App and effects service start, USB ports declared | Legacy SAFX inactive, no USB listening test |
| Ethernet | RTL8153 detected, driver bound | No cable during audit |
| Cellular | Modem and RIL present | No SIM, airplane mode, no 5G/data/voice test |
| Power | External supply retained with battery charging off. Settings, manual maintenance, cancellation and completion tested | The 14-day deadline was simulated offline |
| Cooling | Automatic fan start, 4,037–4,054 RPM measured | Short load test |
| Sensors | Accelerometer and gesture sensor exposed | No other sensors reported |
| Camera and video | No camera exposed, nine hardware OMX video decoders listed | No hardware video encoder reported, decoding untested |

## Base compatibility fixes

1. **EROFS and LZ4** support large physical clusters and correct partial reads for compressed APEX payloads.
2. **BPF JIT and traffic control** supply the Android networking features missing from the original configuration.
3. **Exact dm-verity prefetch** bounds hash reads at the end of loop devices. Hash verification stays active.
4. **Bluetooth JNI compatibility** repairs one fingerprinted APEX library for the reference runtime. This removes a return-address safeguard in that library.
5. **Speaker routing** exports the boot revision before the HAL selects the `_xb` configuration and `QUAT_MI2S_RX`.
6. **Two HIDL 5.0 services** forward devices and effects to the 4.0 vendor HAL. Shared FMQs carry PCM directly.

An early ramdisk binds files from tmpfs. The physical FRP partition is outside this workflow. The default DSU UI change persists for user 0. The optional empty data-directory repair, Wi-Fi region, connectivity check settings, charging settings, maintenance timestamp and WiGig switches also persist. [See the exact boundaries](docs/ARCHITECTURE.md#boot-and-persistence).

## Build and review

- Follow the [build guide](docs/BUILD.md) to prepare your own inputs, reproduce the kernel configuration, compile the bridge and check the overlays before packaging.
- Run `python3 -B scripts/test_offline.py -v` with Python 3.10+, `cpio` and `lz4`. See the [offline audit](docs/AUDIT.md) for release checks and earlier kernel results.
- Read [known issues](docs/KNOWN_ISSUES.md) and the [Download Mode checklist](docs/FLASHING.md) before any write. The helper accepts only `htc_rtx`, Download Mode, slot A and fastboot 33.0.3. It writes **only `boot_a`**. Flashing can cause data loss or a boot loop.

## Licensing

All three companion apps, bridge code, scripts and tools use [Apache-2.0](LICENSE). Kernel patches and configuration changes use [GPL-2.0-only](kernel/LICENSE-GPLv2). Existing per-file licenses and [third-party notices](NOTICE) remain in effect. Supply external inputs under their own terms. Keep locally generated images private. This project is independent of HTC and LineageOS.
