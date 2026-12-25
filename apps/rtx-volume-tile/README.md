# RtxVolumeTile 1.2.0

为没有实体音量键的 HTC 5G Hub 提供一个原生 Android 快捷设置磁贴。最低版本 Android 14（API 34），编译和目标版本 Android 17（API 37）。

- 点按收起快捷设置，呼出系统媒体音量条。使用 `ADJUST_SAME` 和 `FLAG_SHOW_UI`，点按本身不改变音量。
- 长按直接打开系统声音设置。侧边条的外观和显示时间由 SystemUI 控制。
- 展开快捷设置时读取当前媒体音量。图标区分静音、低、中、高四档，副标题显示当前档位与上限或静音状态。支持中英文。窄磁贴只有图标，在系统编辑页拉宽即可看到文字。

## 实现

- `VolumeTileService` 在 `onStartListening()` 更新磁贴，点按时通过不可变 PendingIntent 调用 `startActivityAndCollapse()`。
- `NativeVolumeActivity` 使用系统 `Theme.NoDisplay`。它响应点按和长按，分别调用 `AudioManager.adjustStreamVolume()` 和 `Settings.ACTION_SOUND_SETTINGS`，随后立即退出。

没有桌面入口、常驻服务、广播接收器、网络访问、偏好存储或第三方依赖。应用未申请任何权限。两个组件的 `BIND_QUICK_SETTINGS_TILE` 用于限制调用方。

## 使用

单独安装自行构建并签名的应用后，在快捷设置编辑页添加“音量”。此应用不随 boot 镜像注入。

## 构建

使用 Bash、JDK 21、Android SDK Platform 37.0、Build Tools 37.0.0、OpenSSL、Python 3 和 zip。配置 `ANDROID_HOME` 与 `JAVA_HOME` 后执行

```sh
./build.sh
```

脚本使用 aapt2、javac、D8、zipalign 和 apksigner 生成并校验 `RtxVolumeTile.apk`。采用 APK 签名方案 v3。构建时还会在主机执行 10 项图标选择测试。默认输出到仓库外的 `$HOME/rtx-private/apps/`，可通过 `RTX_APP_OUT` 更改。

首次构建会在 `~/.android/rtx-volume-tile/` 创建 `release.p12` 和 `release.pass`。可通过 `RTX_KEY_DIR` 指定其他私有目录。后续覆盖安装需沿用原签名。请妥善备份两个文件，不要提交到仓库。

## 许可

[Apache License 2.0](LICENSE)
