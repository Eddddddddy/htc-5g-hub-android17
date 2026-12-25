# Known issues and operational limits

## Security and scope

- The reference runs **SELinux Permissive**. The mixer bind uses `u:object_r:vendor_configs_file:s0`, but Enforcing behavior has not been established. Do not assume production isolation or use this configuration for sensitive data.
- The Bluetooth fix removes a Shadow Call Stack safeguard from a single library. It only applies to the pinned GSI runtime combination. Remove the workaround when using a corrected platform. A newer Bluetooth APEX may differ from the one packaged by the base GSI. The runtime guard reports `version-mismatch` and skips the bind.
- The kernel is an older 4.14 vendor branch. These compatibility fixes do not establish current security patch coverage. The build reproduces the reference configuration, including module signing support without compulsory signature enforcement.
- The reference product properties request MTP and ADB. Persisted USB policy and the user's settings can change the active composition. Only use trusted USB hosts.

## Audio

**AudioFX opens, yet the effect may be silent.** The framework mix thread offers `PCM_FLOAT`. The legacy Qualcomm SAFX implementation expects `PCM_16_BIT` at `SET_CONFIG`. A rejected configuration leaves the effect chain inactive. The app and the effects factory can both be running in this state. Format conversion or another effects implementation would be separate work.

**Volume controls.** Use Settings → Sound → Media volume or add the optional [Volume Tile](../apps/rtx-volume-tile/) to Quick Settings. Tap for the system slider or hold for Sound settings. Start at a low level with a familiar local track. The Hub has no dedicated volume rocker. Avoid assuming keyboard shortcuts or phone recovery key combinations work.

**Microphone.** Only the `handset-mic` path changes. Each DEC7 step on the reference codec is 1 dB. The values below are relative to its stock setting. More gain raises both signal and noise, and nearby loud sounds may clip.

| Build option | DEC7 | Use |
|---|---|---|
| `--gain 0` | 100 | Original level |
| `--gain 4` | 104 | Lower noise and clipping risk than the default |
| `--gain 8` | 108 | v7/v8 reference setting for quiet speech |

Rebuild from the original vendor XML for each setting. Other board revisions and alternate routes have not been validated. A2DP, SCO, USB audio and remote submix have configuration or service evidence only. The streamlined audioserver service definition omits the generic VTS test triggers.

## Data and notifications

**Empty data-directory repair is off by default.** The historical first-boot fix was intended for an empty `/data/data` with a stale credential-encryption policy. Use `--repair-empty-data` only after a separate backup and a diagnosis of this exact condition. The helper skips populated paths, symlinks, mount points and an existing backup. It attempts to rename the empty directory once to `/data/data.rtx-old-policy` before `init_user0`. vold then creates a fresh directory. This cannot recover encrypted data. Do not delete or merge app directories as a troubleshooting step.

**The DSU UI setting survives a reboot.** The default oneshot asks PackageManager to disable `com.android.dynsystem` for user 0 after boot completes. This suppresses its notification and hides the UI. It leaves `ro.gsid.image_running=true` intact. A stopped oneshot is expected. Check the active notification list, since channel metadata can remain after a notification disappears. An unsuccessful attempt reports `failed rc=…` and ends.

To retain the UI, build with `--keep-dsu-ui`. This does not re-enable a package disabled earlier. After booting an image without that oneshot, use the system app settings to enable Dynamic System Updates for the owner, or run `pm enable --user 0 com.android.dynsystem` from an authorized Android shell. The next default build will disable it again. Never modify the FRP partition to adjust notifications.

## Power, memory and application limits

- The 70% limit aims to reduce time at high charge. It cannot guarantee battery health or prevent swelling. It does not force discharge. With external power connected and charging stopped the driver can still report Discharging. Check the input and charging readback together.
- The reference verified a manual request, cancellation and completion via Full status. No real 14-day wait was observed. The file named `last_full_epoch` is a scheduling baseline. It can also reflect initialization or cancellation of automatic maintenance. The 32-bit shell accepts synchronized epoch seconds through 2147483647. Invalid clocks suspend calendar scheduling.
- Settings updates normally take several seconds and depend on owner XML changes. A missing grant makes the Settings UI read-only. The reference system allowed tmpfs app access under Permissive and logged policy denials. An incompatible app directory can prevent startup. Omit the APK when uncertain.
- zRAM expansion can be deferred under memory pressure. Swap recovery after a write failure is best effort. The post-boot charge service enforces swappiness even when charging limits are disabled.

## Hardware coverage

The [support matrix](../README.md#hardware-status) distinguishes detection from exercise. Cellular 5G, voice, Ethernet traffic and sustained hardware decoding remain unverified. The fan ran at 4,037–4,054 RPM during a short load test. This does not establish sustained cooling performance.

The pre-fix deep-sleep failure discarded every scan result. After the timestamp fix, v11 passed all 20 results through the framework and connected on 5 GHz in a post-boot check. Wake operation is also reported by the operator. Long suspend cycles have yet to be stress-tested.

A USB-C DP Alt Mode monitor displayed a 4K picture. After removal, the Hub could fail to enumerate on a USB host. The v11 HS PHY fix built and cold-booted. Repeated display attachment, removal and USB host reconnection still require a monitor and device retest.

**中文验证边界**　风扇已在短时负载下自动起转。4K 输出和 USB 主机重连是两项独立测试，后者仍待多轮实机复测。5 GHz 指 Wi-Fi 频段，未验证蜂窝 5G。单次满充、取消及复位已有真机记录，14 天到期由离线模拟覆盖。限充不保证防止鼓包，内存不足时 zRAM 扩容会延后。
