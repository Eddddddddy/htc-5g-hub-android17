# HTC Download Mode and recovery

**Writing an incompatible boot image can leave the Hub unable to start. Data loss is possible.** These are operator instructions for a later, deliberate write. No build, test or audit step runs them. The helper has no automatic recovery if a write fails.

## v2.0 review before a write

Record whether Battery Guard was included, the local signing identity and the old charge and WiGig settings. Check the original system app directory before enabling injection. A restore removes the new RAM mounts on reboot. The charge settings, maintenance timestamp, permission state and persistent WiGig properties can outlast the image. An independently installed Volume Tile also remains installed.

**中文提示**　以下命令仅用于今后经确认的人工操作。先核对机型、A 槽、备份与摘要。回退仅恢复内核和 ramdisk，不能撤销充电设置、维护时间、应用授权和 WiGig 持久属性。测试期间无需连接设备。

## Before connecting

- Confirm that the device is an **HTC 5G Hub, product `htc_rtx`**, already configured to accept your own compatible slot-A boot image. This guide assumes the matching GSI, vendor stack and partition layout are already in place. Stop if a prerequisite is unknown.
- Have a tested way back into HTC Download Mode even if Android cannot boot. Do not rely solely on ADB or an untested volume-key combination. The Hub lacks conventional dedicated volume keys.
- Back up personal data. Keep an independently verified, known-working v1 boot image for **the same device, slot and system setup**, plus its original SHA-256, on another computer or external storage. A build template is not automatically a recovery backup.
- Confirm partition capacity against your own records. The 96 MiB build limit is only a reference ceiling. Use stable power, a reliable data cable and one connected device. Close other phone-management tools.
- Use **platform-tools fastboot 33.0.3**. The script checks the tool version. Do not substitute a command that writes multiple partitions if any check fails.

**Only `boot_a` may be written.** Leave `boot_b`, both slots of `system`, `vendor`, `product`, `odm`, `dtbo`, `vendor_boot`, `init_boot`, `recovery`, `super`, `userdata`, `metadata`, `persist`, `frp`, `misc`, radio firmware, bootloader, partition tables and every other partition untouched. Never erase, format, change slots or use a bulk flash command.

## Enter the right mode

Use a shell at the repository root. Set `TOOLS` to the directory containing your copy of platform-tools. Make sure your shell resolves both utilities there. Enter Download Mode from an already authorized Android session only when ready.

```sh
export PATH="$TOOLS:$PATH"
export FASTBOOT="$TOOLS/fastboot"
fastboot --version
adb reboot download
sleep 12
fastboot devices
fastboot getvar boot-mode
fastboot getvar product
fastboot getvar current-slot
```

Require exactly one target and all three independent results.

| Variable | Required value |
|---|---|
| `boot-mode` | `download` |
| `product` | `htc_rtx` |
| `current-slot` | `a` |

Generic bootloader mode can return an empty product or refuse writes. If a value is empty, ambiguous, different or unavailable, **stop**. Re-establish the correct mode and identity before retrying. Do not continue past a refusal.

## One guarded write

Set `NEW_SHA256` to the trusted 64-digit digest recorded at build review. Use an independently stored value. Recomputing it from an unreviewed download as the expected argument would defeat the file check.

```sh
sh scripts/flash_boot_a.sh --flash "$OUT/boot_a.img" "$NEW_SHA256"
```

The helper checks file length, SHA-256 and legacy header shape before querying a target. It requires the pinned tool, binds subsequent commands to the single detected device and rechecks the three variables. It checks the image again just before writing. Its only write is `fastboot flash boot_a` with the selected file. The helper reboots only after success. A failed write can leave a partial image. Stay in Download Mode, retain power and assess recovery.

## One-command restore

Return to HTC Download Mode using the same procedure if Android starts. If already there after a failed write, skip the Android reboot step. With Android unavailable, use only a previously validated device-specific recovery route. If Download Mode cannot be reached, stop and seek qualified recovery help.

Set `BACKUP` to your known-working private image path and `BACKUP_SHA256` to its separately saved digest. Repeat the identity checks above. The following command uses exactly the same guards and destination.

```sh
sh scripts/flash_boot_a.sh --restore "$BACKUP" "$BACKUP_SHA256"
```

This restores the old boot image, including its kernel and ramdisk. It cannot undo package state, persistent settings or a data-directory rename. See [known issues](KNOWN_ISSUES.md) before attempting further changes.

## Quiet checks after a successful boot

After Android finishes starting, use Settings to confirm landscape orientation, Wi-Fi and Bluetooth state. These optional read-only checks do not play or record sound.

```sh
adb shell getprop sys.boot_completed
adb shell getprop ro.devicerev
adb shell getprop ro.gsid.image_running
adb shell getprop init.svc.rtx_audio_hal_5_bridge
adb shell getprop init.svc.audioserver
adb shell getprop rtx.mixer.fix
adb shell getprop rtx.bt.fix
adb shell getprop rtx.dsu.fix
adb shell getprop rtx.zram.state
adb shell getprop rtx.charge.state
adb shell getprop init.svc.wigighalsvc
adb shell getprop init.svc.wigignpt
adb shell getprop rtx.batteryguard.grant
```

On v2.0, allow time for zRAM to settle. A successful state includes `algo=lz4` and `swappiness=120`. Check the charge mode against actual capacity and input power. Both WiGig services should be stopped. Only an injected build should report `granted` or `already-granted` and show the Battery settings entry. Check that the original apps remain visible.

For the reference setup expect boot completion 1, revision 2, image-running true, both audio processes running, successful mixer relabel and bind, and Bluetooth status `bound`. With the default DSU policy the expected state is `disabled rc=0` or `already-disabled`. An older restore image may lack these properties entirely. Avoid publishing device identifiers, dumps or raw logs.
