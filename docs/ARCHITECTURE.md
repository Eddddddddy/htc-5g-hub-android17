# Inside the HTC RTX port

The GSI supplies framework code and modern system services. The existing vendor installation supplies the board-specific HALs, firmware and audio routes. The kernel and ramdisk provide the compatibility layer between them.

## 1. Read compressed APEX payloads correctly

The GSI root uses **ext4**. Individual APEX payloads can use **EROFS**, including LZ4 data spanning multiple physical pages per compression cluster. A small logical read can still require a much larger compressed input. The reference failure included a 32 KiB input for 4 KiB of output.

[0003](../kernel/0003-erofs-backport.patch) adds the EROFS implementation and Kconfig wiring. [0004](../kernel/0004-linux-5.15-lz4.patch) updates LZ4 to Linux 5.15 semantics, including the partial decode output bound. [0005](../kernel/0005-erofs-big-pcluster.patch) redirects an unsafe in-place overlap to the copy path when input pages outnumber output pages. An exact-size decode returns zero to the EROFS caller, allowing the scratch-buffer copy to finish. A short decode remains an I/O error.

## 2. Restore Android networking prerequisites

The [defconfig delta](../kernel/0007-rtx-defconfig.patch) starts from the HTC tree's SM8150 performance configuration. It enables the arm64 BPF JIT and the BPF traffic classifier and action. The build also checks the BPF syscall, cgroups, ingress and classifier actions. The always-on JIT option stays unset. Compiling the JIT provides the runtime capability. A successful compile alone cannot prove that a particular filter is running.

Vendor modules are tied to the exported kernel ABI. The original acceptance checked 2,705 versioned dependencies across 32 modules without missing or mismatched entries. The current build compares the complete symbol-version file against that reference. No vendor modules are packed.

## 3. Bound hash prefetch

APEX loop devices have a hard end. The downstream dm-verity target expanded small reads to a minimum length, at times 256 blocks. Near the end of the hash area that request could extend past the loop limit. Early userspace resets raced with another writer.

[0006](../kernel/0006-dm-verity-exact-prefetch-v2.patch) requests exactly `hash_block_end - hash_block_start + 1` hash blocks. The old minimum defaults to zero and is read-only in sysfs. Verification is still performed. The previous guard could no longer write the parameter and exited. This source build omits that redundant binary and its init writes.

## 4. Match the Bluetooth runtime

The reference Bluetooth APEX contained ARM64 code built with Shadow Call Stack (SCS). The surrounding runtime did not initialize x18 as that library expected. A constructor tried to save its return address through an invalid pointer and Bluetooth repeatedly crashed before discovery.

[The offline patcher](../overlay/scripts/patch_bt_scs.py) checks the input SHA-256 and size, then substitutes NOPs for the two audited SCS encodings inside that build's aligned text section. Both counts (18,070 and 19,160) and the final digest must match. A different build fails closed. A matching runtime and library built together are preferable for security. The compatibility patch removes SCS protection inside this library.

After the odsign wait and before zygote starts, a script compares the live APEX and staged digests, then bind-mounts the RAM copy. An updated or mismatched APEX is skipped. No APEX archive is rewritten.

## 5. Choose the wired speaker path

A missing `ro.devicerev` let the vendor HAL choose the `_xa` route, driving `SEC_MI2S_RX`. On revision 2 the connected pins instead carry QUAT MI2S. The amplifier could be powered and unmuted while receiving no samples.

The [init fragment](../overlay/init.rtx.rc.fragment) exports `ro.boot.devicerev` during early-init. Revision 2 selects `_xb`, `QUAT_MI2S_RX` and AFE port `0x1006` feeding the TAS2557. The separate mic change targets only `handset-mic` → `DEC7 Volume`. After vendor mount, the post-fs action labels the RAM copy `vendor_configs_file` and binds it before the audio HAL starts.

## 6. Present a matched pair of HIDL factories

The reference framework probes down to audio 5.0 and requires device and effects factories of the same major version. The HTC services implement 4.0. The [manifest fragment](../audio-bridge/vintf/audio_bridge_manifest_fragment.xml) declares two 5.0 default instances on hwbinder. Both register in the [same process](../audio-bridge/src/rtx_audio_bridge.cpp) under the audioserver UID. Android init can restart it on vendor service death.

```text
AudioFlinger / AudioPolicy
    |  HIDL 5.0 devices + effects
    v
RTX bridge  ---- HIDL 4.0 controls ---->  HTC HAL  ---->  DSP
    |                                        ^
    +-- returns queue descriptors            |
audioserver <========== shared PCM FMQ ======+
```

Control structures are converted field by field where needed. For compatible queue entries, the [conversion code](../audio-bridge/src/bridge_convert.h) checks size and alignment, duplicates native handles and retains grantors and quantum. This shares the same mapped buffers. The bridge has no PCM relay thread. Matching size alone cannot establish protocol compatibility with future HALs. The effects service can register even when a particular effect rejects the mix format.

## 7. Resume, scanning and cooling

[0008](../kernel/0008-max31760-quiet-log.patch) changes the powered-off message at `max31760.c:706` from `dev_info` to `dev_dbg`. The ten-second polling interval and HTC fan control stay intact.

[0009](../kernel/0009-hsphy-resume-power-fix.patch) handles a suspend path that can remove HS PHY power after cable detach. In `phy-msm-snps-hs.c`, resume takes `phy_lock`, restores supplies, then enables clocks. If power fails it unlocks and returns the error with the suspended flag intact. This targets USB device enumeration after a display is disconnected. DisplayPort link training is separate.

[0010](../kernel/0010-cfg80211-bss-boottime-fix.patch) samples `ktime_get_boot_ns()` in both cfg80211 BSS reporting paths. Driver timestamps could lag by the time spent asleep. Android 17 then discarded even fresh results as stale. The new timestamp represents receipt in cfg80211 on the same suspend-aware clock as the framework. It cannot recover the original over-the-air observation time.

## 8. Post-boot services and companions

- [zRAM](../overlay/scripts/rtx_zram_tune.sh) checks for an active 2,684,354,560-byte LZ4 swap. Before replacing active swap it requires available memory to cover used swap plus 256 MiB. A shortfall defers the resize. The script tries to recover on failure and publishes `rtx.zram.state`.
- [Charge protection](../overlay/scripts/rtx_charge_limit.sh) runs at low priority without a wakelock. With external power online, it writes 0 to HTC `charger_control` at the limit and 1 five percentage points below it. It checks `battery_charging_enabled`, retries mismatches with backoff and publishes `rtx.charge.state`. The same loop restores swappiness to 120.
- At startup and when the owner’s Settings XML timestamp or inode changes, the daemon reads three `Settings.Global` values. The loop sleeps four seconds between checks. `rtx_charge_limit` accepts 50–100 or 0. A missing key falls back to `persist.rtx.charge_limit`, then 70. Both 0 and 100 disable limiting and maintenance. `rtx_charge_maint_days` accepts 0 (off), 7, 14 (default) or 30. `rtx_charge_maint_now` requests one cycle at 1 or cancels it at 0.
- An automatic cycle also sets the request key so the UI can cancel it. A manual cancellation leaves the schedule unchanged. Cancelling an automatic cycle starts a fresh interval. At 100%, a Full status, a charge-done flag or ten minutes continuously at 100% completes the cycle, resets the request and restores the limit. A valid clock seeds the first interval. The script rejects out-of-range epochs before 32-bit arithmetic.
- WiGig property triggers stop only `wigighalsvc` and `wigignpt`, including restarts. The statistics and wireless display services `wifilearner` and `wifidisplayhalservice` remain available.
- [Battery Guard](../apps/rtx-battery-guard/) uses Settings metadata to appear in the Battery category. Its only permission is `WRITE_SECURE_SETTINGS`. A bounded [oneshot](../overlay/scripts/rtx_battery_guard_grant.sh) checks the installed system path and existing grant before granting it to user 0. The UI writes settings only on user action. [Volume Tile](../apps/rtx-volume-tile/) is a separate, permission-free application.

**中文摘要**　内核保留原风扇控制，仅降低停转日志级别。USB 恢复时在锁内先供电再开时钟。两条 Wi-Fi 扫描路径均按含休眠时间的时钟记录接收时刻。开机后独立运行 zRAM 调整和充电守护，默认 70% 停充、65% 恢复。守护约每 4 秒检查设置文件变化，不持续查询三个设置键。取消自动维护会重新起算周期，取消手动维护保留原周期。

## 9. Network & internet settings in v2.1.0

[RtxWifiRegion 1.1.0](../apps/rtx-wifi-region/) exports two `IA_SETTINGS` activities under `com.android.settings.category.ia.wireless`. Its sole declared permission is `WRITE_SECURE_SETTINGS`. With `--wifi-region-apk`, `sys.boot_completed=1` starts two independent init services.

- [rtx_wifi_region_grant](../overlay/scripts/rtx_wifi_region_grant.sh) is a oneshot. It checks the owner package path up to 12 times. Only an exact match for `/system/system_ext/app/RtxWifiRegion/RtxWifiRegion.apk` allows a grant. It checks permission readback and reports `rtx.wifiregion.grant`.
- [rtx_wifi_region](../overlay/scripts/rtx_wifi_region.sh) runs as root with idle I/O priority. It checks the owner settings file timestamp and inode every two seconds and reads `rtx_wifi_country_code` through Settings when they change. Missing or invalid values select `AUTO` and clear the forced country. A valid ISO code is reapplied on boot and when the interface returns. The daemon requests a scan, compares the framework country with `iw reg get` for `phy#0` and uses the driver’s 2.4 GHz band edge. The framework’s older AP capability list can be stale.

**Wi-Fi Region Code** reads `rtx.wifi.region.state`. A typical confirmed value is `override:cfg=CN:active=CN:ch24=1-13:err=none`. While applying, the public daemon sends `pending` with `err=none` so the 1.1.0 UI shows progress. Wi-Fi off, apply failure and verification timeout are reported explicitly. The UI never infers active channels from the selection alone.

**Network Connectivity Check** observes and writes six Global settings directly. The [profile table](../apps/rtx-wifi-region/#网络连通性检测) covers the primary and fallback URLs, HTTPS flag and mode. Android NetworkStack runs the probes. No app service or internet permission is needed. System defaults clear all six overrides.

## Boot and persistence

1. The first [init](../overlay/init) locates only `system_a` by partition name, mounts ext4 read-only with `noload` and checks the Android init and bootstrap linker.
2. A 32 MiB tmpfs at the existing `/system/lib64/hwasan` mount point holds the staged files. Five early binds cover the service file, two property files, main init configuration and framework manifest.
3. With either or both system APKs, init saves the original `/system/system_ext/app` as a bind at `sysext_app_orig`, mounts a 4 MiB tmpfs over the app directory and rebinds each original child. The loop also handles hidden entries and regular files. A symlink, conflicting name or failed bind stops boot. It copies only selected APKs with mode 0644 and their scripts with mode 0755. Both apps share a single mount. With neither APK, the app mount and both grants are omitted. The Wi-Fi daemon is packaged only with its APK.
4. `switch_root` passes control to Android init. Post-fs installs the mixer overlay. Immediately before `init_user0`, an **opt-in** repair may rename an empty legacy directory so vold can create a new one. Bluetooth runs before zygote. The DSU oneshot starts asynchronously after boot completion.

| Change | Lifetime |
|---|---|
| Kernel and ramdisk in `boot_a` | Until another boot image is written |
| tmpfs, framework, mixer and Bluetooth binds | One boot, recreated by this image |
| `ro.gsid.image_running=true` | Boot property retained for the reference GSI's persistent-data-block handling. No direct FRP access |
| User 0 disabled state of `com.android.dynsystem` | Stored by PackageManager until re-enabled. The script attempts up to five times with a 14-second budget |
| Battery Guard and Wi-Fi APKs, scripts and original app binds | Recreated in memory only when packaged |
| `rtx_wifi_country_code` and the six `captive_portal_*` keys | Survive reboot and may survive removal of the overlay. Select AUTO and system defaults before removing the app to clear overrides |
| Global charge settings, `/data/misc/rtx_battery/last_full_epoch`, both persistent WiGig switches and package permission records | Can survive restoring a boot image. PackageManager reconciles apps on boot |
| Empty-directory rename, Android data and persisted settings | Survive a boot image restore. No cleanup or data deletion is performed by the helper |

Only the mounts are RAM-only. Restoring `boot_a` cannot reverse user data changes. See [recovery](FLASHING.md) and [limitations](KNOWN_ISSUES.md).
