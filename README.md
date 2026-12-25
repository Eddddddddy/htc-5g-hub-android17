# HTC 5G Hub · Android 17

[简体中文](README.zh-CN.md) · [Build](docs/BUILD.md) · [Flash and restore](docs/FLASHING.md) · [Architecture](docs/ARCHITECTURE.md) · [Known issues](docs/KNOWN_ISSUES.md)

An unofficial, source-only port for **HTC 5G Hub (`htc_rtx`), slot A**. It combines a Linux 4.14.84-perf kernel, an Android 17 LineageOS 24.0 GSI and the existing Android 9 vendor stack. The reference was an ARM64 EXT4 build (`CP2A.260605.016`), board revision 2, with SELinux **Permissive**.

**Start with an already compatible GSI on `system_a`, a matching vendor installation and a tested recovery path.** This project builds a private `boot_a` image. It provides no firmware, GSI, device binaries or stock configuration dumps. It cannot convert an arbitrary stock installation. Keep a known-good slot-A boot backup and its SHA-256 off the device.

## Hardware status

The table summarizes prior device tests. v6 had audible testing, v7 used silent output and a brief microphone capture, and v8 checked service state and overlays without playback or recording. The repackaged sources have only been tested offline.

| Area | Reference result | Limits |
|---|---|---|
| Boot, launcher, storage | Android 17 boots, ADB available, MediaProvider running | Existing data policy matters |
| Display and GPU | 1280 × 720 landscape, 60 Hz, Adreno 640, GLES 3.2 | No long-duration benchmark |
| Wi-Fi | 5 GHz connection and scanning confirmed | Other bands and hotspot unverified |
| Bluetooth | Enable, disable and discovery work | Pairing, A2DP and SCO audio untested |
| Speaker and built-in mic | Playback and capture confirmed through the bridge | Adjustable input gain, no dedicated volume keys |
| AudioFX and USB audio | App and effects service start, USB ports declared | Legacy SAFX inactive, no USB listening test |
| Ethernet | RTL8153 detected, driver bound | No cable during audit |
| Cellular | Modem and RIL present | No SIM, airplane mode, no 5G/data/voice test |
| Power and thermals | AC charging and temperature readings, fan driver present | Fan under load and deep suspend/wake unverified |
| Sensors | Accelerometer and gesture sensor exposed | No other sensors reported |
| Camera and video | No camera exposed, nine hardware OMX video decoders listed | No hardware video encoder reported, decoding untested |

## Six fixes

1. **EROFS and LZ4** support large physical clusters and correct partial reads for compressed APEX payloads.
2. **BPF JIT and traffic control** supply the Android networking features missing from the original configuration.
3. **Exact dm-verity prefetch** bounds hash reads at the end of loop devices. Hash verification stays active.
4. **Bluetooth JNI compatibility** repairs one fingerprinted APEX library for the reference runtime. This removes a return-address safeguard in that library.
5. **Speaker routing** exports the boot revision before the HAL selects the `_xb` configuration and `QUAT_MI2S_RX`.
6. **Two HIDL 5.0 services** forward devices and effects to the 4.0 vendor HAL. Shared FMQs carry PCM directly.

An early ramdisk binds files from tmpfs. The physical FRP partition is outside this workflow. The default DSU UI change persists for user 0. The optional empty data-directory repair also persists. [See the exact boundaries](docs/ARCHITECTURE.md#boot-and-persistence).

## Build and review

- Follow the [build guide](docs/BUILD.md) to prepare your own inputs, reproduce the kernel configuration, compile the bridge and check the overlays before packaging.
- Run `python3 -B scripts/test_offline.py -v` with Python 3.10+, `cpio` and `lz4`. See the [offline audit](docs/AUDIT.md) for the checked snapshot.
- Read [known issues](docs/KNOWN_ISSUES.md) and the [Download Mode checklist](docs/FLASHING.md) before any write. The helper accepts only `htc_rtx`, Download Mode, slot A and fastboot 33.0.3. It writes **only `boot_a`**. Flashing can cause data loss or a boot loop.

## Licensing

Project bridge code, scripts and tools use [Apache-2.0](LICENSE). Kernel patches and configuration changes use [GPL-2.0-only](kernel/LICENSE-GPLv2). Existing per-file licenses and [third-party notices](NOTICE) remain in effect. Supply external inputs under their own terms. Keep locally generated images private. This project is independent of HTC and LineageOS.
