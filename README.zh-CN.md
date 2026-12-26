# HTC 5G Hub · Android 17 · v2.1.0

[English](README.md) · [构建](docs/BUILD.md) · [刷写与回退](docs/FLASHING.md) · [架构](docs/ARCHITECTURE.md) · [已知问题](docs/KNOWN_ISSUES.md)

这是面向 **HTC 5G Hub（`htc_rtx`）A 槽**的非官方纯源码移植。它将 Linux 4.14.84-perf 内核、Android 17 LineageOS 24.0 GSI 与现有 Android 9 vendor 软件栈组合使用。参考环境为 ARM64 EXT4 版本（`CP2A.260605.016`）、硬件修订版 2，SELinux 为 **Permissive（宽容模式）**。

**开始前，`system_a` 上须已有兼容的 GSI、匹配的 vendor 环境和实测可用的恢复途径。** 本项目用于在本地生成私有的 `boot_a` 镜像。仓库不分发固件、GSI、设备二进制或原厂配置文件，也不能直接把任意原厂系统转换为此环境。请将已确认可启动的 A 槽 boot 备份及其 SHA-256 保存在设备之外。

## v2.1.0 新增功能

运行 `(cd apps/rtx-wifi-region && ./build.sh && ./verify.sh)` 构建并验证 [RtxWifiRegion 1.1.0](apps/rtx-wifi-region/)。按[构建指南](docs/BUILD.md#optional-companion-builds)传入 `--wifi-region-apk`，即可在**设置 → 网络和互联网**中加入两个原生入口。

- **Wi-Fi 地区码**默认 `AUTO`，由系统按 SIM 卡或出厂设置选择地区。可按所在地选择 CN、US、JP、GB、DE、HK、TW、SG 或其他有效的两位 ISO 码。v12 守护在重启和重新开启 Wi-Fi 后恢复选择。当地规定和驱动允许时，可扫描 2.4 GHz 信道 12、13。
- **网络连通性检测**直接修改 Android 17 的 `captive_portal_*` 设置。默认探测地址超时导致 Wi-Fi 显示叹号或误报无网络时，可切换到小米、华为、Google CN 或自定义 HTTP / HTTPS 地址，也可关闭检测或恢复系统默认。保存后重新开关一次 Wi-Fi。应用本身不发起网络请求。

## 已有功能

- **内存**。启动后若可用内存充足，将 zRAM 扩至 2.5 GiB，采用 LZ4 压缩。充电守护会在 `vm.swappiness` 漂移时恢复为 120。
- **长期插电保护**。默认 70% 时通过 HTC 驱动停充并保持外部直通供电，降至 65% 恢复充电。每 14 天安排一次满充校准。可选的[电池充电保护](apps/rtx-battery-guard/)集成到**设置 → 电池**，可立即维护或取消。减少长期满电时间不能保证杜绝鼓包。
- **温控风扇**。负载下实测物理风扇自动起转，转速超过 4,000 RPM。补丁 0008 仅将每 10 秒重复的停转日志降为调试级。
- **连接恢复**。补丁 0010 用 `CLOCK_BOOTTIME` 修复深睡后 Wi-Fi 扫描结果被全部过滤的问题。补丁 0009 让 USB-C HS PHY 恢复时先供电再开时钟，多轮显示器热插拔待复测。
- **音量磁贴**。独立[下拉磁贴](apps/rtx-volume-tile/)用 81 行原生 Java 调出系统媒体音量条，点按不改变音量。参考 APK 约 12.5 KiB。

仓库只含源码，三个应用均可用本地 SDK 离线构建。网络和电池应用可分别选装。两者都省略时不挂载应用目录，充电守护照常运行。

## 硬件支持情况

下表汇总截至 v12 的既有真机记录。音频播放与采集依据 v6、v7 的测试。本次 v2.1.0 源码集成仅做离线验证。

| 项目 | 参考结果 | 验证边界 |
|---|---|---|
| 启动、桌面、存储 | Android 17 可启动，ADB 可用，MediaProvider 运行正常 | 受已有数据策略影响 |
| 显示与 GPU | 1280 × 720 横屏、60 Hz、Adreno 640、GLES 3.2 | 未做长时间性能测试 |
| USB-C / DisplayPort | DP Alt Mode 外接 4K 显示器已出画面 | v11 已构建并通过冷启动验证，显示器与主机间多轮热插拔待实机复测 |
| Wi-Fi | 据使用反馈，深睡唤醒后扫描和 5 GHz 连接正常。v11 开机后扫描保留 20/20 条结果，v12 在 CN 模式下扫描到信道 13 的接入点 | 未做长时间休眠压力测试，热点未验证 |
| 蓝牙 | 启用、停用和扫描发现正常 | 未测试配对、A2DP 和 SCO 音频 |
| 扬声器与内置麦克风 | 已通过桥接验证播放和采集 | 输入增益可调，无独立实体音量键 |
| AudioFX 与 USB 音频 | 应用和效果服务可启动，USB 端口已声明 | 旧版 SAFX 未生效，未做 USB 听测 |
| 有线网络 | 已识别 RTL8153 并绑定驱动 | 审计时未接网线 |
| 蜂窝网络 | 检测到基带和 RIL | 无 SIM、飞行模式，未验证 5G、数据或通话 |
| 供电 | 已验证外部直通停充、设置入口、单次维护、取消及完成复位 | 14 天自动到期由离线测试模拟 |
| 散热 | 温控自动起转，实测 4,037–4,054 RPM | 短时负载测试 |
| 传感器 | 加速度与手势传感器可见 | 未报告其他传感器 |
| 相机与视频 | 未暴露相机，列出 9 个 OMX 硬件视频解码器 | 未报告硬件编码器，未实测解码 |

## 基础兼容性修复

1. **EROFS 和 LZ4** 支持大物理压缩簇，修复压缩 APEX 载荷的部分读取。
2. **BPF JIT 与流量控制** 补齐原配置缺少的 Android 网络功能。
3. **dm-verity 精确预读** 限制 loop 设备末尾的哈希读取范围，保留哈希校验。
4. **蓝牙 JNI 兼容修复** 只处理与参考运行环境及哈希匹配的 APEX 库，会移除这个库中的一项返回地址保护。
5. **扬声器路由** 在 HAL 选取配置之前导出启动时的硬件修订值，使其选择 `_xb` 配置和 `QUAT_MI2S_RX`。
6. **HIDL 5.0 双服务** 将设备和效果接口转发给 4.0 vendor HAL，PCM 直接走共享 FMQ。

早期 ramdisk 从 tmpfs 绑定覆盖文件。整个流程不操作物理 FRP 分区。默认针对用户 0 的 DSU 界面变更会持久保留，可选的空数据目录修复、Wi-Fi 地区码、连通性检测配置、充电设置、维护时间和 WiGig 开关也会保留。[查看持久化边界](docs/ARCHITECTURE.md#boot-and-persistence)。

## 构建与审核

- 按照[构建指南](docs/BUILD.md)准备自有输入，复现内核配置、编译音频桥，并在封装前检查覆盖内容。
- 使用 Python 3.10+、`cpio` 和 `lz4` 运行 `python3 -B scripts/test_offline.py -v`。本版验证和此前的内核检查见[离线审计](docs/AUDIT.md)。
- 写入前请阅读[已知问题](docs/KNOWN_ISSUES.md)与 [Download Mode 检查表](docs/FLASHING.md)。辅助脚本只接受 `htc_rtx`、Download Mode、A 槽与 fastboot 33.0.3，**仅写入 `boot_a`**。刷写可能导致数据丢失或循环重启。

## 开源协议

三个配套应用、自研音频桥、脚本与工具采用 [Apache-2.0](LICENSE)。内核补丁与配置差异遵循 [GPL-2.0-only](kernel/LICENSE-GPLv2)。原文件许可证及[第三方声明](NOTICE)继续有效。外部输入须遵循其各自的使用条款，本地生成的镜像请私下保管。本项目独立于 HTC 和 LineageOS。
