# Offline reviews · 离线审计

## v2.1.0

- 27 synthetic host tests cover all four app combinations, one shared mount, init service selection, the combined size limit, grant path checks, country list parity, Wi-Fi restart and mismatched driver reports.
- RtxWifiRegion 1.1.0 passed 4,266 region and 415 connectivity assertions. Battery Guard passed 75 assertions and Volume Tile passed 10 icon cases. Each app built outside Git with a separate disposable signing identity. All three passed alignment and v3 signature checks.
- `--check-overlays` accepted all four combinations with signed APKs, a synthetic system directory and mixer, and a matching private Bluetooth input. The APK verifier rejected all four wrong app/slot pairs.
- The public integration was tested offline. Device observations refer to the v12 reference build. This release check did not build or flash a device image.

本次审核使用仓库外的临时密钥，检查两个可选应用的四种组合、授权路径和地区回读。v12 真机记录与公开源码的离线检查分开列示。下方内核重建和镜像回读数据属于 v2.0。

## v2.0 offline review · 离线审计

The review covered the working tree, including untracked and ignored paths, excluding Git's internal database. All source inputs were read-only. Kernel compilation used an existing Linux toolchain container with networking disabled. No hardware, device utilities or flash operations were used. No release was published.

### Results

| Check | Observed result |
|---|---|
| Inventory | All 81 files passed `file` and UTF-8 decoding. No binaries, signing material, images, archives, links, bytecode caches or ignored artifacts |
| Privacy and scope | No personal host paths, device identifiers, network names, IP or MAC addresses, private keys or excluded boot-chain modifications identified. The scan included the supplied literals and 15 distinct network names from private reference results |
| Source integrity | Three new patches match their supplied files byte for byte. App Java sources, manifests, resources, licenses and original Battery Guard tests match their sources. Local Markdown targets resolve and all 23 XML files parse |
| Syntax | Five Python files passed compilation. Thirteen shell scripts and ramdisk init passed `sh -n`. All three Bash scripts also passed `bash -n` |
| Host tests | 22 passed. Coverage includes patch order, init actions, WiGig scope, optional APK checks, app rebinding, grant idempotence, zRAM headroom, charge thresholds, cached settings, epoch overflow, maintenance and the existing boot, audio and Bluetooth tests |
| Kernel | Patches 0001–0010 applied with zero fuzz. DTC 1.7.2, olddefconfig, ARM64 kernel and modules built. The resulting `4.14.84-perf` symbol-version file matched the baseline, v9 and v11 byte for byte |
| Volume Tile 1.2.0 | 81 production Java lines, 10 icon tests passed, 12,802-byte signed APK |
| Battery Guard 1.0.0 | 75 Java assertions passed. Checked Settings metadata, permission, 47 translated strings, compiled XML and DEX. Signed APK measured 33,539 bytes |
| App packaging | Both apps passed ZIP alignment and v3 signature verification under JDK 21 and SDK Build Tools 37.0.0 using disposable external keys. The builder rejected Volume Tile in the Battery Guard slot |
| Private inputs | Checked both optional paths against a read-only ext4 GSI, nested Bluetooth CAPEX, original mixer XML and a matching reference bridge. Five existing system app directories were visible in the GSI |
| Boot round trip | Built each variant twice with the rebuilt kernel. Outputs matched byte for byte within each variant. Checked the v1 header and ID, both template DTBs, newc ownership, file modes, init and service payloads. With the APK there were 37 archive entries and 22,937,600 image bytes. Without it there were 35 entries and 22,913,024 bytes |

### Reproduce the checks

From the project root, use Python 3.10+, a POSIX shell, cpio and LZ4. For the private scan, set `PRIVATE_PATTERNS` to a file outside the checkout with one literal per line. Do not place personal search terms in this repository.

```sh
set -eu
cache=$(mktemp -d)
trap 'rm -rf "$cache"' EXIT
export PYTHONPYCACHEPREFIX="$cache"
python3 -m py_compile scripts/*.py overlay/scripts/*.py
for f in overlay/init overlay/scripts/*.sh kernel/*.sh audio-bridge/*.sh scripts/*.sh apps/*/*.sh; do
  sh -n "$f"
done
for f in apps/*/*.sh; do bash -n "$f"; done
python3 -B scripts/test_offline.py -v
find . -path ./.git -prune -o -type f -exec file {} +
git diff --check
if [ -n "${PRIVATE_PATTERNS:-}" ]; then
  status=0
  grep -riFl --exclude-dir=.git -f "$PRIVATE_PATTERNS" . || status=$?
  test "$status" = 1
fi
```

Use [the build guide](BUILD.md) for the full kernel, app and private image checks. Each build requires local tools and matching inputs. A fresh SDK or container installation is a separate preparation step. Legacy device-tree warnings and optional pkg-config probes appeared during the successful kernel build. The existing audio bridge was verified by digest. Its toolchain was not rebuilt in this review.

| Reference | SHA-256 |
|---|---|
| Kernel configuration | `2cf257b70973590408bdac02361639c55e59f0ad9fdea2d62fc83af04c4f0902` |
| Module symbol versions | `29139fe80f8d3afb1fb674147c9f8cc5068cb81d61dc5ba21fd4ae7e265784be` |
| Bridge | `226144ff738421e1458e4e7c90e05a14be99c0a30bf1a0a7fdd9d522cd3f9745` |
| Bluetooth JNI after patch | `421b56b1667117bc3fae3547c03c79d7aad5a0f249b1fca62e82e95d823c0bf4` |
| Mixer at +8 dB | `eae9a0a5e271b18cb37415a84d6c8e3b8ea257371d8cced9eccdf6ea7bc585b4` |

### Evidence limits · 验证边界

Shell tests use temporary files and simulated Android commands. They cannot prove live mounts, SELinux behavior, charge current or suspend timing. The v11 reference checked 32 vendor modules and cold boot. This review compared exported symbol versions. The public ramdisk has additional checks and optional features, so its bytes differ from historical builds. Different signing keys or toolchains can change output sizes and hashes.

工作树共 81 个文本文件，含未跟踪文件，不含 Git 内部数据库。22 项主机测试、音量磁贴 10 项图标测试、电池应用 75 项 Java 断言全部通过。断网重建内核后，符号版本文件与基线、v9、v11 逐字节一致。两种封装均在仓库外重复构建并解包核对，测试密钥只用于本次离线审核。

本次没有连接设备。4K 出画面、风扇转速、直通停充和 Wi-Fi 状态来自既有记录或使用反馈。v11 已构建并冷启动，多轮 DP 显示器热插拔后的 USB 重连仍待实机复测。14 天维护到期由模拟时钟验证。详见[已知问题](KNOWN_ISSUES.md)。
