# HTC 5G Hub · Android 17

[English](README.md) · [构建](docs/BUILD.md) · [刷写与回退](docs/FLASHING.md) · [架构](docs/ARCHITECTURE.md) · [已知问题](docs/KNOWN_ISSUES.md)

这是面向 **HTC 5G Hub（`htc_rtx`）A 槽**的非官方纯源码移植。它将 Linux 4.14.84-perf 内核、Android 17 LineageOS 24.0 GSI 与现有 Android 9 vendor 软件栈组合使用。参考环境为 ARM64 EXT4 版本（`CP2A.260605.016`）、硬件修订版 2，SELinux 为 **Permissive（宽容模式）**。

**开始前，`system_a` 上须已有兼容的 GSI、匹配的 vendor 环境和实测可用的恢复途径。** 本项目用于在本地生成私有的 `boot_a` 镜像。仓库不分发固件、GSI、设备二进制或原厂配置文件，也不能直接把任意原厂系统转换为此环境。请将已确认可启动的 A 槽 boot 备份及其 SHA-256 保存在设备之外。

## 硬件支持情况

下表汇总此前的真机测试。v6 进行了有声听测，v7 验证了静音输出和短时麦克风采集，v8 仅检查服务与覆盖状态，未播放或录音。重新整理后的源码仅做过离线验证。

| 项目 | 参考结果 | 验证边界 |
|---|---|---|
| 启动、桌面、存储 | Android 17 可启动，ADB 可用，MediaProvider 运行正常 | 受已有数据策略影响 |
| 显示与 GPU | 1280 × 720 横屏、60 Hz、Adreno 640、GLES 3.2 | 未做长时间性能测试 |
| Wi-Fi | 已验证 5 GHz 连接与扫描 | 其他频段和热点未验证 |
| 蓝牙 | 启用、停用和扫描发现正常 | 未测试配对、A2DP 和 SCO 音频 |
| 扬声器与内置麦克风 | 已通过桥接验证播放和采集 | 输入增益可调，无独立实体音量键 |
| AudioFX 与 USB 音频 | 应用和效果服务可启动，USB 端口已声明 | 旧版 SAFX 未生效，未做 USB 听测 |
| 有线网络 | 已识别 RTL8153 并绑定驱动 | 审计时未接网线 |
| 蜂窝网络 | 检测到基带和 RIL | 无 SIM、飞行模式，未验证 5G、数据或通话 |
| 供电与散热 | 已验证交流供电充电和温度读数，存在风扇驱动 | 未验证高负载风扇及深度休眠唤醒 |
| 传感器 | 加速度与手势传感器可见 | 未报告其他传感器 |
| 相机与视频 | 未暴露相机，列出 9 个 OMX 硬件视频解码器 | 未报告硬件编码器，未实测解码 |

## 六项核心修复

1. **EROFS 和 LZ4** 支持大物理压缩簇，修复压缩 APEX 载荷的部分读取。
2. **BPF JIT 与流量控制** 补齐原配置缺少的 Android 网络功能。
3. **dm-verity 精确预读** 限制 loop 设备末尾的哈希读取范围，保留哈希校验。
4. **蓝牙 JNI 兼容修复** 只处理与参考运行环境及哈希匹配的 APEX 库，会移除这个库中的一项返回地址保护。
5. **扬声器路由** 在 HAL 选取配置之前导出启动时的硬件修订值，使其选择 `_xb` 配置和 `QUAT_MI2S_RX`。
6. **HIDL 5.0 双服务** 将设备和效果接口转发给 4.0 vendor HAL，PCM 直接走共享 FMQ。

早期 ramdisk 从 tmpfs 绑定覆盖文件。整个流程不操作物理 FRP 分区。默认针对用户 0 的 DSU 界面变更会持久保留，可选的空数据目录修复也会保留。[查看持久化边界](docs/ARCHITECTURE.md#boot-and-persistence)。

## 构建与审核

- 按照[构建指南](docs/BUILD.md)准备自有输入，复现内核配置、编译音频桥，并在封装前检查覆盖内容。
- 使用 Python 3.10+、`cpio` 和 `lz4` 运行 `python3 -B scripts/test_offline.py -v`。本次验证范围见[离线检查报告](docs/AUDIT.md)。
- 写入前请阅读[已知问题](docs/KNOWN_ISSUES.md)与 [Download Mode 检查表](docs/FLASHING.md)。辅助脚本只接受 `htc_rtx`、Download Mode、A 槽与 fastboot 33.0.3，**仅写入 `boot_a`**。刷写可能导致数据丢失或循环重启。

## 开源协议

自研音频桥、脚本与工具采用 [Apache-2.0](LICENSE)。内核补丁与配置差异遵循 [GPL-2.0-only](kernel/LICENSE-GPLv2)。原文件许可证及[第三方声明](NOTICE)继续有效。外部输入须遵循其各自的使用条款，本地生成的镜像请私下保管。本项目独立于 HTC 和 LineageOS。
