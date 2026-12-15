# Aster 0.12.0 · 夜航

**[下载 VirtualBox 整机](https://github.com/SFGFDSD/Aster/releases/download/v0.12.0/Aster-0.12.0-VirtualBox.7z)**　·　[发行说明](https://github.com/SFGFDSD/Aster/releases/tag/v0.12.0)　·　[第一次使用](START-HERE.md)　·　[教程工坊](https://github.com/SFGFDSD/Aster-Workshop)

![Aster 0.12.0 夜航黑桌面](docs/screenshots/desktop-120.webp)

Aster 是一个从虚拟硬盘启动的 x86-64 中文桌面系统。它有自己的内核、PrismFS 文件系统、窗口和桌面；网页由 WebKitGTK 提供支持，媒体播放使用 GStreamer 等组件。原生桌面不依赖浏览器显示。

## 0.12.0 有什么变化

- **更清晰的文字**：改善 0.11.0 的字体显示，本系统使用 MiSans 字体。
- **夜航新外观**：夜航黑默认使用「湖光立体」图标；「轻彩 · 首版」及其他图标风格仍可自由切换。
- **专属应用图标**：哔哩哔哩和放映室使用不同的图标；哔哩哔哩在各套图标风格中有相应样式。
- **更灵活的侧栏**：窄侧栏和宽侧栏均可选择左侧或右侧，并调整了右侧栏下的桌面时钟位置。
- **网页与工具**：内置浏览器、文件、便笺、星板、照片和放映室；可在浏览器中将网页添加为独立应用。

| 启动台 | 外观设置 |
| :---: | :---: |
| ![启动台与系统工具](docs/screenshots/launcher-120.webp) | ![外观设置与 0.12.0 版本](docs/screenshots/settings-120.webp) |

*图片为 0.12.0 客体实际截图，分辨率 1280 × 800。*

## 开始使用

1. 下载 [Aster-0.12.0-VirtualBox.7z](https://github.com/SFGFDSD/Aster/releases/download/v0.12.0/Aster-0.12.0-VirtualBox.7z)，完整解压到一个新的可写目录，不要覆盖已有虚拟机。
2. 在 VirtualBox 7.x 中选择 **添加**，打开解压目录中的 `Aster.vbox`，然后启动 **Aster 0.12.0**。默认网络为 NAT，网线已连接。
3. 使用左下角星标打开启动台；按 `F6` 打开设置，通过「外观」切换主题、图标和布局。关机请使用启动台中的「关机」。

下载文件 SHA-256：

```text
c027ba8db73d4219b44688241f9bece1afa1b525ceedda18a0610ee8e4707aac
```

## 使用须知

这是独立新机，不会自动迁移旧机资料。建议保留旧机并备份重要数据。网页持久化申请、部分网页卡顿、网页资料校验失败及个别环境的闪黑仍待排查；未启用 WebKit 进程沙箱，不建议用于敏感资料或重要账户。

[构建说明](docs/BUILD.md) · [系统指南](docs/GUIDE.md) · [网站资料](docs/SITES.md) · [第三方组件与许可](third-party/README.md)
