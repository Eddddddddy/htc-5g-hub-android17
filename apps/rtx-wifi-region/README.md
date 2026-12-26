# RtxWifiRegion

HTC 5G Hub 的原生 Wi-Fi 地区码和网络连通性检测设置页，面向 Android 17 / LineageOS 24.0 GSI。版本 1.1.0（versionCode 2），最低 API 34，编译与目标 API 37。使用 Android SDK View，提供中英文、深浅色主题和自适应单选列表。

## 系统集成

包名 `dev.rtx.wifiregion`。两个 Activity 均在「设置 → 网络和互联网」下注册，导出供 Settings 启动，排除最近任务，不接收外部配置参数。无桌面入口、Service、广播接收器、联网或定位权限。

| 发现项 | 值 |
| --- | --- |
| Intent action | `com.android.settings.action.IA_SETTINGS` |
| Intent category | `android.intent.category.DEFAULT` |
| `com.android.settings.category` | `com.android.settings.category.ia.wireless` |

| Activity | 中英文入口标题 | 标题与摘要资源 | 图标 |
| --- | --- | --- | --- |
| `.WifiRegionActivity` | Wi-Fi 地区码 / Wi-Fi Region Code | `entry_title`、`entry_summary` | `ic_wifi_region` |
| `.CaptivePortalActivity` | 网络连通性检测 / Network Connectivity Check | `portal_title`、`portal_summary` | `ic_connectivity` |

唯一声明的权限是 `android.permission.WRITE_SECURE_SETTINGS`。系统集成时须为该包实际授权并允许读取守护属性，单独安装 APK 或声明权限不保证入口可见或可写。无权限时页面只读。应用不调用 Wi-Fi 控制接口，不写属性，不修改启动镜像。

## 与 dsh 守护的契约

用户选择预设或确认自定义输入后，应用用 `Settings.Global.putString` 写入 `rtx_wifi_country_code`。缺省按 `AUTO` 处理，打开页面不会补写。无效存量值按自动显示并提示重新选择。手动地区必须是两位 ASCII 字母，按大写 ISO 3166-1 alpha-2 存储。应用固定使用 249 个代码，拒绝空格、数字、非 ASCII 字母、保留码及超长输入，不截断粘贴内容。

| 选项 | 2.4 GHz 参考信道 |
| --- | --- |
| AUTO | 跟随 SIM 卡或出厂默认 |
| CN、GB、DE、HK、SG | 1–13 |
| US、TW | 1–11 |
| JP | 1–14 |
| 其他有效 ISO 码 | 以守护回报为准 |

守护负责实际应用配置并更新只读属性 `rtx.wifi.region.state`。按下面顺序回写一行，各字段间不加空格。

```text
<mode>:cfg=<AUTO|CC>:active=<CC|UNKNOWN>:ch24=<1-11|1-13|1-14|UNKNOWN>:err=<none|code>
```

| 字段 | 语义 |
| --- | --- |
| `mode` | 首段无键名。`auto` 自动、`override` 手动、`pending` 处理中、`error` 失败 |
| `cfg` | 守护已读取的目标值，`AUTO` 或大写 ISO 码 |
| `active` | 实际生效的大写 ISO 码，无法确认时用 `UNKNOWN` |
| `ch24` | 当前信道范围 `1-11`、`1-13`、`1-14` 或 `UNKNOWN` |
| `err` | 无错误时为 `none`，错误码采用非空短标识符，支持 ASCII 字母、数字和 `_.+-` |

示例

```text
auto:cfg=AUTO:active=US:ch24=1-11:err=none
pending:cfg=CN:active=US:ch24=1-11:err=none
override:cfg=CN:active=CN:ch24=1-13:err=none
error:cfg=JP:active=UNKNOWN:ch24=UNKNOWN:err=wifi_off
```

页面进入前台或成功保存后，工作线程通过固定命令 `/system/bin/getprop rtx.wifi.region.state` 立即读取一次，再每秒读取一次，共 5 次重试。新选择会取消上一轮，离开前台即停止。属性缺失或无权读取时显示温和提示。回报与当前目标不同会标明是上次回报。手动模式仅在配置、实际地区都匹配且无错误时显示已应用。状态卡完全依赖守护提供的信道，不以预设范围代替实测。

## 网络连通性检测

新入口与 Wi-Fi 地区码和 dsh 守护相互独立。它只读写下面六个 `Settings.Global` 键，进入前台时读取并监听其变化，离开即注销监听。应用不发起网络请求。顶部显示存储的模式和地址，缺省地址显示「系统默认」。六个值必须完整匹配才能选中对应模式。存量配置混合或异常时显示当前地址，不自动改写。

| 键 | 含义 |
| --- | --- |
| `captive_portal_mode` | 检测开关 |
| `captive_portal_use_https` | 使用 HTTPS |
| `captive_portal_http_url` | HTTP 主地址 |
| `captive_portal_https_url` | HTTPS 主地址 |
| `captive_portal_fallback_url` | 首选备用地址 |
| `captive_portal_other_fallback_urls` | 其他备用地址 |

下表中小米、华为、Google CN 分别代表 `connect.rom.miui.com`、`connectivitycheck.platform.hicloud.com`、`connectivitycheck.gstatic.com`。预设使用路径 `/generate_204`，主地址分别使用 HTTP 和 HTTPS，备用地址均使用 HTTP。清空时写入 `null`。

| 选项 | mode / use_https | HTTP 和 HTTPS 主地址 | 备用 | 其他备用 |
| --- | --- | --- | --- | --- |
| 系统默认（Google） | 均清空 | 均清空 | 清空 | 清空 |
| 小米 | 1 / 1 | 小米 | 华为 | Google CN |
| 华为 | 1 / 1 | 华为 | 小米 | Google CN |
| Google CN 节点 | 1 / 1 | Google CN | 小米 | 华为 |
| 自定义 | 1 / 1 | 两个独立输入值 | 自定义 HTTP | 清空 |
| 关闭检测 | 0 / 清空 | 均清空 | 清空 | 清空 |

自定义地址分别以 `http://` 和 `https://` 开头，每个上限 2048 字符。使用 URI 解析并验证主机和端口，不做 DNS 解析。拒绝空白、控制字符、用户信息、片段和无效主机名。支持 ASCII 主机名、IPv4 和带方括号的 IPv6。

六键写入无法保证原子性。应用只写发生变化的键，最后更新检测开关，完整回读匹配后提示重新开关一次 Wi-Fi。失败时尽力恢复本次修改并重新显示实际值。关闭检测后不再显示 Wi-Fi 叹号，公共 Wi-Fi 的网页认证登录页也不会自动弹出。

## 离线构建与验证

依赖 Bash、JDK 21、Android SDK Platform 37、Build Tools 37.0.0、zip、OpenSSL、Python 3。可指定 `JAVA_HOME` 和 `ANDROID_HOME` 或 `ANDROID_SDK_ROOT`。

```sh
./build.sh
./verify.sh
```

默认产物为 `$HOME/rtx-private/apps/RtxWifiRegion.apk`。可为两个脚本设置相同的 `RTX_APP_OUT` 目录。临时文件、密钥和产物均需位于工程外。首次构建会在仓库外创建 `$HOME/.android/rtx-wifi-region/release.p12` 和 `release.pass`，使用独立 RSA 3072 位密钥及 APK Signature Scheme v3。可用 `RTX_WIFI_KEY_DIR` 指定私有目录。`verify.sh` 对照本地签名证书核验 APK。后续升级请保留该签名身份，不要分享或提交私钥和口令。

`verify.sh` 运行纯 JVM 测试、ZIP 对齐及签名验证，核对编译后的 Settings 元数据、权限、资源、双语占位符和 DEX 契约，输出大小和 SHA-256。所有验证均在主机完成，不连接设备。打包时传入 `--wifi-region-apk`，详见[构建指南](../../docs/BUILD.md)。同包升级需使用原签名。切换到数据分区的更新包后，路径检查不会为该路径重新授予系统权限。

只运行纯 Java 测试时，在 JDK 21 环境下执行以下命令。

```sh
(
    set -eu
    work="$(mktemp -d)"
    trap 'rm -r "$work"' EXIT
    javac --release 17 -Xlint:all -Werror -encoding UTF-8 -d "$work" \
        src/dev/rtx/wifiregion/*State.java tests/*StateTest.java
    java -cp "$work" dev.rtx.wifiregion.RegionStateTest
    java -cp "$work" dev.rtx.wifiregion.CaptivePortalStateTest
)
```

构建、验证脚本和部分界面资源沿用并改编自 RtxBatteryGuard。[Apache License 2.0](LICENSE)
