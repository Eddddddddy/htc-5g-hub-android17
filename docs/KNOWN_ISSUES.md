# Known issues and operational limits

## Security and scope

- The reference runs **SELinux Permissive**. The mixer bind uses `u:object_r:vendor_configs_file:s0`, but Enforcing behavior has not been established. Do not assume production isolation or use this configuration for sensitive data.
- The Bluetooth fix removes a Shadow Call Stack safeguard from a single library. It only applies to the pinned GSI runtime combination. Remove the workaround when using a corrected platform. A newer Bluetooth APEX may differ from the one packaged by the base GSI. The runtime guard reports `version-mismatch` and skips the bind.
- The kernel is an older 4.14 vendor branch. These compatibility fixes do not establish current security patch coverage. The build reproduces the reference configuration, including module signing support without compulsory signature enforcement.
- The reference product properties request MTP and ADB. Persisted USB policy and the user's settings can change the active composition. Only use trusted USB hosts.

## Audio

**AudioFX opens, yet the effect may be silent.** The framework mix thread offers `PCM_FLOAT`. The legacy Qualcomm SAFX implementation expects `PCM_16_BIT` at `SET_CONFIG`. A rejected configuration leaves the effect chain inactive. The app and the effects factory can both be running in this state. Format conversion or another effects implementation would be separate work.

**Volume controls.** Use Settings → Sound → Media volume or a software volume panel. Start at a low level with a familiar local track. The Hub has no dedicated volume rocker. Avoid assuming keyboard shortcuts or phone recovery key combinations work.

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

## Hardware coverage

The [support matrix](../README.md#hardware-status) distinguishes detection from exercise. The SIM-less audit cannot establish cellular, voice or 5G service. There was no Ethernet link, fan stress test or deep sleep/wake cycle. Registration of hardware codecs does not confirm real-time playback. A quiet v8 boot did not repeat the earlier speaker or microphone tests.
