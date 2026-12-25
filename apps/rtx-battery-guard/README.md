# RtxBatteryGuard

HTC 5G Hub 的系统充电保护设置页。包名 `dev.rtx.batteryguard`，版本 1.0.0，编译及目标 API 37，最低 API 34。应用使用原生 Android View，提供中文、英文及深浅色主题。宽屏并排显示电池状态与设置，窄屏上下排列。

## 系统集成

入口为 `dev.rtx.batteryguard/.BatteryGuardActivity`。系统 Settings 使用 `com.android.settings.action.IA_SETTINGS` 和 `android.intent.category.DEFAULT` 发现此 Activity。入口元数据如下。

| Activity 元数据 | 值 |
| --- | --- |
| `com.android.settings.category` | `com.android.settings.category.ia.battery` |
| `com.android.settings.title` | `@string/entry_title`，电池充电保护 / Battery Charge Protection |
| `com.android.settings.summary` | `@string/entry_summary`，静态摘要 |
| `com.android.settings.icon` | `@drawable/ic_battery_guard` |

v2.0 打包时使用 `--battery-guard-apk` 注入本地构建的应用。开机服务核对系统包路径后，为该包授予 `android.permission.WRITE_SECURE_SETTINGS`，并允许其读取 `rtx.charge.state`。这是 APK 声明的唯一权限。APK 使用独立签名。仅声明权限不会自动取得授权。没有权限时页面显示只读提示。

页面只在前台每 2 秒读取一次守护属性和全局设置。电量、充电状态使用 BatteryManager，电压和温度使用系统电池快照的毫伏及 0.1°C 字段。没有桌面入口、常驻服务、定时任务、联网或第三方依赖。应用不直接控制充电硬件，不写系统属性或 sysfs。

## v10/v11 充电守护接口

只在用户操作时用 `Settings.Global.putString` 写入以下十进制整数字符串。页面打开及刷新均不补写默认值，守护应采用相同的缺省值。

| 键 | 合法取值 | 缺省值 |
| --- | --- | --- |
| `rtx_charge_limit` | `60`、`70`、`80`、`90`、`100`，100 不限充 | `70` |
| `rtx_charge_maint_days` | `0`、`7`、`14`、`30`，0 关闭定期维护 | `14` |
| `rtx_charge_maint_now` | `1` 请求单次满充，`0` 取消或复位 | `0` |

守护负责执行充电策略，完成单次维护后将 `rtx_charge_maint_now` 复位为 `0`，恢复原上限并更新状态。应用在收到维护状态前显示待处理提示。取消按钮总是写入 `0`。周期维护开始时守护会将此键置为 `1`，以便用户取消。

通过固定命令 `/system/bin/getprop rtx.charge.state` 只读取得守护快照。示例取自 v10 接口约定。

```text
hold:lim=70:res=65:pt=1:cap=100:chg=0:maint=0:last=1798180000:days=14
```

| 字段 | 含义 |
| --- | --- |
| 第一段 | `hold` 停充，`charge` 充电，`idle` 未接电源，`disabled` 不限充，`maint` 维护，`error` 错误 |
| `lim` / `res` | 守护实际生效上限 / 恢复充电阈值，单位为百分比 |
| `pt` / `chg` | 直通供电标志 / 充电使能回读，均为 0 或 1 |
| `cap` | 电量百分比，在系统实时电量不可用时作为备用值 |
| `maint` | 1 表示正在满充维护，0 表示未在维护 |
| `last` | 周期起算时间（Unix 秒），在首次初始化、满充完成或取消自动维护时更新，0 表示暂无记录 |
| `days` | 已生效的维护周期天数，缺失时采用全局配置 |

下次校准剩余天数按 `max(0, ceil((last + days × 86400 − 当前 Unix 秒) / 86400))` 计算。维护关闭时隐藏该项。时间缺失或异常时显示破折号。旧版守护缺少扩展字段时页面仍可读取基础状态。属性不可读时显示等待上报，保留系统电池读数。

## 离线构建和验证

需要 Bash、JDK 21、Android SDK Platform 37.0、Build Tools 37.0.0、zip、OpenSSL 和 Python 3。配置 `JAVA_HOME` 和 `ANDROID_HOME` 后执行

```sh
./build.sh
./verify.sh
```

默认输出到仓库外的 `$HOME/rtx-private/apps/RtxBatteryGuard.apk`。可为两个脚本设置相同的 `RTX_APP_OUT` 目录。两个脚本都不连接设备。验证覆盖状态解析、日期边界、请求与复位、注入元数据、编译后资源、DEX 契约、ZIP 对齐、APK 签名和 SHA-256。v10 已验证系统入口与守护联动。本次集成仅做离线验证。

首次构建在 `~/.android/rtx-battery-guard/` 生成专用的 `release.p12` 和 `release.pass`。可设置 `RTX_BATTERY_KEY_DIR` 指向私有签名目录。请保留原签名用于升级，勿将密钥或口令提交到仓库。

[Apache License 2.0](LICENSE)
