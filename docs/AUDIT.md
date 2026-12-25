# Offline release review

This snapshot covers the source tree before the first commit. The repository was initialized on `main` with no staged files, commits or remotes. No phone was connected or queried. No device utility, firmware writer or restore operation was run.

## Results

| Check | Result |
|---|---|
| Inventory | 39 worktree files totaling 500,537 bytes (488.8 KiB), including this report |
| Text and filenames | All pass `file` and UTF-8 decoding. No binary files, forbidden artifacts, links, bytecode caches or ignored worktree files |
| Privacy and scope | Case-insensitive recursive grep returned zero matches for all five requested strings. Additional checks covered personal path prefixes, earlier network labels, nearby device names, serials, address patterns, boot identifiers and excluded scope |
| Syntax | All 5 Python files passed `python3 -m py_compile` with caches outside the repository. All 7 shell files and the extensionless ramdisk init passed `sh -n` |
| Local links and sources | Local Markdown file targets resolve. Kernel patch filenames use relative paths or the standard new-file marker. Original upstream attribution remains intact |
| Host tests | 8 passed, covering input rejection, init ordering, properties, manifest conflicts, microphone scope, gzip/newc, LZ4 and the v1 header |
| Kernel | Seven patches applied without fuzz. DTC 1.7.2, configuration, ARM64 kernel and module builds passed in an isolated Ubuntu 18.04 ARM64 toolchain container. Both pinned configuration and symbol-version digests matched |
| Audio bridge | Regenerated HIDL 5.0 headers with host hidl-gen, reused generated 4.0 and curated platform headers and linked a temporary ARM64 executable with NDK r30. Reference SHA-256 matched |
| Private inputs | Read-only ext4 GSI, nested Bluetooth CAPEX and original mixer input exercised. Checked property edits, framework declarations, init hooks and optional repair. Both binary and mixer transformations matched the recorded digests in memory |
| Flash helper | Static checks only, including syntax of the embedded Python verifier and the single allowed write target |

## Reproduction boundaries

The kernel script was exercised using an existing toolchain image. The Dockerfile's package installation and the full fresh platform-header workflow were not independently rebuilt. Legacy device-tree warnings and a deprecated C++ iterator warning remain. No binaries were placed in Git. Boot layout and compression used synthetic test data. No deployable image was produced or hardware-tested. Prior hardware results in the README refer to the original port.

The public build omits the obsolete prefetch daemon, verifies Bluetooth digests at runtime, and makes empty-directory repair opt-in. It derives all framework files from local inputs. These changes preclude assuming byte identity for the entire historical boot image.

| Matched reference | SHA-256 |
|---|---|
| Kernel configuration | `2cf257b70973590408bdac02361639c55e59f0ad9fdea2d62fc83af04c4f0902` |
| Module symbol versions | `29139fe80f8d3afb1fb674147c9f8cc5068cb81d61dc5ba21fd4ae7e265784be` |
| Bridge | `226144ff738421e1458e4e7c90e05a14be99c0a30bf1a0a7fdd9d522cd3f9745` |
| Bluetooth JNI after patch | `421b56b1667117bc3fae3547c03c79d7aad5a0f249b1fca62e82e95d823c0bf4` |
| Mixer at +8 dB | `eae9a0a5e271b18cb37415a84d6c8e3b8ea257371d8cced9eccdf6ea7bc585b4` |

## Worktree inventory

Byte counts use file lengths. Git's two local metadata files were also checked separately and excluded from the source total. All results below are text. Descriptions are abbreviated from `file`.

| Path | Bytes | Type |
|---|---:|---|
| `.gitignore` | 585 | ASCII |
| `LICENSE` | 11,357 | ASCII |
| `NOTICE` | 2,363 | ASCII |
| `README.md` | 4,321 | UTF-8 |
| `README.zh-CN.md` | 4,182 | UTF-8 |
| `audio-bridge/build_bridge.sh` | 3,956 | Shell |
| `audio-bridge/src/bridge_convert.h` | 15,212 | C/C++ |
| `audio-bridge/src/rtx_audio_bridge.cpp` | 54,787 | C/C++ |
| `audio-bridge/src/rtx_log.h` | 552 | C/C++ |
| `audio-bridge/vintf/audio_bridge_manifest_fragment.xml` | 454 | XML |
| `docs/ARCHITECTURE.md` | 6,808 | UTF-8 |
| `docs/AUDIT.md` | 5,551 | ASCII |
| `docs/BUILD.md` | 11,183 | UTF-8 |
| `docs/FLASHING.md` | 5,132 | ASCII |
| `docs/KNOWN_ISSUES.md` | 4,252 | UTF-8 |
| `kernel/0001-htc-step84.patch` | 59,686 | Unified diff |
| `kernel/0002-build-fix.patch` | 906 | Unified diff |
| `kernel/0003-erofs-backport.patch` | 213,179 | Unified diff |
| `kernel/0004-linux-5.15-lz4.patch` | 28,986 | Unified diff |
| `kernel/0005-erofs-big-pcluster.patch` | 427 | Unified diff |
| `kernel/0006-dm-verity-exact-prefetch-v2.patch` | 1,415 | Unified diff |
| `kernel/0007-rtx-defconfig.patch` | 9,703 | Unified diff |
| `kernel/Dockerfile` | 654 | ASCII |
| `kernel/LICENSE-GPLv2` | 18,092 | ASCII |
| `kernel/build_kernel.sh` | 2,850 | Shell |
| `overlay/audioserver.rc` | 548 | ASCII |
| `overlay/init` | 2,469 | Shell |
| `overlay/init.rtx.rc.fragment` | 900 | ASCII |
| `overlay/props/rtx_overlay.prop` | 212 | ASCII |
| `overlay/scripts/patch_bt_scs.py` | 1,596 | Python |
| `overlay/scripts/patch_mixer_xb.py` | 2,016 | Python |
| `overlay/scripts/rtx_bt_fix.sh` | 773 | Shell |
| `overlay/scripts/rtx_fix_data.sh` | 736 | Shell |
| `overlay/scripts/rtx_hide_dsu.sh` | 1,569 | Shell |
| `overlay/scripts/rtx_mixer_fix.sh` | 1,206 | Shell |
| `scripts/build_boot_img.py` | 8,186 | Python |
| `scripts/flash_boot_a.sh` | 2,318 | Shell |
| `scripts/overlays.py` | 6,655 | Python |
| `scripts/test_offline.py` | 4,760 | Python |
