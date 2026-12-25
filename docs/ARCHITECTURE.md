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

## Boot and persistence

1. The first [init](../overlay/init) locates only `system_a` by partition name, mounts ext4 read-only with `noload` and checks the Android init and bootstrap linker.
2. A 32 MiB tmpfs at the existing `/system/lib64/hwasan` mount point holds the staged files. Five early binds cover the service file, two property files, main init configuration and framework manifest. `switch_root` passes control to Android init.
3. Post-fs installs the mixer overlay. Immediately before `init_user0`, an **opt-in** repair may rename an empty legacy directory so vold can create a new one. Bluetooth runs before zygote. The DSU oneshot starts asynchronously after boot completion.

| Change | Lifetime |
|---|---|
| Kernel and ramdisk in `boot_a` | Until another boot image is written |
| tmpfs, framework, mixer and Bluetooth binds | One boot, recreated by this image |
| `ro.gsid.image_running=true` | Boot property retained for the reference GSI's persistent-data-block handling. No direct FRP access |
| User 0 disabled state of `com.android.dynsystem` | Stored by PackageManager until re-enabled. The script attempts up to five times with a 14-second budget |
| Empty-directory rename, Android data and persisted settings | Survive a boot image restore. No cleanup or data deletion is performed by the helper |

Only the mounts are RAM-only. Restoring `boot_a` cannot reverse user data changes. See [recovery](FLASHING.md) and [limitations](KNOWN_ISSUES.md).
