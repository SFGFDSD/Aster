# Aster 0.10.0 · 折芒

**一台能从虚拟硬盘启动的 x86-64 中文桌面。** 拖动 VirtualBox 的外边框，桌面会按主机给出的像素重新排布。网页也能放上桌面，像应用一样单独打开。

**[下载整机 · 89.92 MB](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-VirtualBox.7z)**　·　[发行页与校验](https://github.com/SFGFDSD/Aster/releases/tag/v0.10.0)　·　[图解 PDF](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-Guide.pdf)　·　[交互手册](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-QuickStart.html)　·　[教程与试验台](https://github.com/SFGFDSD/Aster-Workshop)

[![Aster 0.10.0 进入全屏，文件窗口留在左上方，极光下的帆船与任务栏完整可见](docs/screenshots/aurora.webp)](docs/screenshots/aurora.webp?raw=true)

*VirtualBox 7.2.22 的实际客体画面。Linux、IEM 软件执行，Host+F 后读回 2560 × 1440；封面缩小用于阅读，下方的操作图从本版实帧裁切，点击可放大。*

## 第一次开机

1. Windows 或 Linux 的 x86-64 电脑，开启硬件虚拟化，准备 VirtualBox 7.x。只需 [Aster-0.10.0-VirtualBox.7z](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-VirtualBox.7z)，**不用下载源码，不用装增强光盘**。
2. 正常关闭旧机并备份，在**新目录**里完整解压。保留未启动的原件，复制整个目录供试用。管理器点 **添加**，选副本中的 `Aster-0.10.0/Aster.vbox`，不是 `.vdi`，也不是「导入 OVA」。
3. 保留 BIOS、VBoxVGA、64 MiB 显存、3D 关闭与 2 GiB 内存。第一次先断开虚拟网线，再选 **Aster 0.10.0 → 启动**。用完从客体左下角 **Aster → 关机**，等管理器显示「已关闭」。

<details><summary>认准文件 · SHA-256 与版本</summary>

`Aster-0.10.0-VirtualBox.7z` · 89,917,137 字节

```text
ee04bd8523222774480f72b1d45c39adf67f0cfbab1ff1cccedda372695199c4
```

[这一版的校验表](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-SHA256SUMS) 核对下载件；解压目录中的 `SHA256SUMS` 核对未启动的 `.vdi` 和 `.vbox`。登记或开机都会改变文件。GitHub 的 **Code → Download ZIP** 和自动生成的两份 Source code 都不是开机包。请从上面写明版本的链接下载，不要靠 Latest 猜版本。

</details>

> 这是开发预览。Aster 自己实现内核、设备驱动、PrismFS 和桌面，浏览器与媒体使用 WebKitGTK、GStreamer 等现有组件。WebKit 进程沙箱未启用，NAT 不是安全隔离。请用测试环境，不登录、不复制机密、不存放唯一的资料副本。

## 拖窗、全屏，试一段中文

| 显示与主机 | 便笺里多一行 |
| :---: | :---: |
| [![设置显示与主机：分辨率、自动跟随与本次共享开关](docs/screenshots/display.webp)](docs/screenshots/display.webp?raw=true) | [![Aster 便笺收到来自隔离主机的两行文字，并另加一行 a20](docs/screenshots/notes.webp)](docs/screenshots/notes.webp?raw=true) |
| `左 Ctrl + 左 Alt + D` 看真实尺寸。试着把鼠标移出，再拖 VirtualBox 外框。 | 两端都开启后，从主机复制两行测试文字。`F3` 开便笺，Tab 到正文，再粘贴。 |

- **整机全屏**用 `Host + F`，再按一次退出；Windows 默认 Host 键通常是右 Ctrl。`F11` 是网页全屏。看不清时用 `左 Ctrl + 左 Alt + 0` 回到 1280 × 800；再点「恢复跟随」。
- **共享纯文字默认关**。在可信测试机上，把宿主剪贴板换成无敏感内容的文字。VirtualBox 选择「共享剪贴板 → 双向」，Aster 点「本次启用」。便笺里添一行后全选、复制，回宿主粘贴核对。用毕断开两端，不开放文件传输。不会清空已保存的内容或剪贴板历史。
- **网页另测**。在 `Window.html` 自动聚焦的多行框里粘贴两行，用 `Ctrl + End` 到末行后再续写，复制和剪切都核对了主机实收。IEM 下这次剪切到主机读回约 49 秒，别连按，也不要把剪切当备份。 手动复测请看 [文字边界与步骤](docs/FOLD.md)。

## 网页拿到了哪两张图？

| 浏览器 · 确认前 | 独立应用 · 收到后 |
| :---: | :---: |
| [![在普通标签里，从三张合成照片中选中 2.jpg 和 10.jpg，确认按钮显示 2 项](docs/screenshots/choose.webp)](docs/screenshots/choose.webp?raw=true) | [![独立的 Pair 网页逐个读文件，显示两个名字、字节数和 CRC32](docs/screenshots/receipt.webp)](docs/screenshots/receipt.webp?raw=true) |

同一份离线 `Pair.html`，在普通标签和独立应用中分别试过。网页自己读文件内容，关机后再从盘里核对。多选得到 **61 字节**，只含 `2.jpg` 和 `10.jpg`；单选对照 **39 字节**。另一次回环表单测试中，取消时没有 POST，确认后服务器收到了两份和原图逐字节相同的 JPEG。

自己试：[下载交换工具和合成样例](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-Transfer.zip) → [导入 Pair 与三张图](docs/FOLD.md) → [核对实际回执](https://github.com/SFGFDSD/Aster-Workshop/tree/main/results/0.10.0/browser)。操作图为本版在 QEMU TCG 的实帧，样例不是预装内容。网页请求多选才会交多份文件；不支持上传整个目录。

## 旧机不动，新机冷启动

| 迁移后的回声笺 | 内置短片 Orbit |
| :---: | :---: |
| [![从 dev.2 测试盘迁入本版，关机冷启后在回声笺的读回区看到 FoldJS 718](docs/screenshots/echo.webp)](docs/screenshots/echo.webp?raw=true) | [![浏览器内置本地播放器与 Orbit 的轨道画面](docs/screenshots/orbit.webp)](docs/screenshots/orbit.webp?raw=true) |
| 看下方数据库**读回区**，不是输入框。合成数据的文字、编号和 UTC 在旧机冷启和迁入后保持一致。 | `F4` 打开内置 16 秒影片。另录制虚拟声卡的输出，比对双声道，画面和声音分开判定。 |

0.10.0 默认是一台新空机。先保留旧机完整备份，取正常关机后的独立完整克隆和本版新空盘。在交换工具中先用 `--plan` 核对，再向不存在的新目录输出。**不要写旧盘，不要直接把快照基盘当成当前资料。** 回退时关掉新机，再开原机；新机产生的更改不会自动带回去。

[从 dev.2 迁移](docs/TRANSFER.md#dev2) · [其他版本与恢复](docs/TRANSFER.md) · [离线工具](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-Transfer.zip) · [PrismFS 2](docs/PRISM.md)

## 实测范围与工程

- **VirtualBox**：Linux、隔离的 X11，Qt 前端实拖、进出全屏、鼠标移出与便笺回贴。启动测试用另一份 992 MiB、IEM、Null 音频配置。未在 Windows 硬件加速环境或真实扬声器上验收。
- **QEMU**：单 CPU TCG，桌面、浏览器、迁移、故障恢复与 AC97。这批 QEMU 录音的本地和分段用例各跑 2 次，4 份都达到双声道全重叠门槛。 内置片和本地分段测试不代替在线站点、原视频、口型同步或实际听感。
- **存储异常**：QEMU 有一次导入测试盘启动时进入只读保护，未能打开测试页。停机副本与输入相同，后续九次复查未复现；原因未定。遇到存储警告请停止写入、保留原盘和备份。 [读回及处置](docs/RESULTS.md)
- **资料分工**：本仓库保留构建源码与 [回归测试](tests/)。[Aster Workshop](https://github.com/SFGFDSD/Aster-Workshop) 收录图文手册、旧版 PDF、浏览器练习、测试快照和可复核的合成记录，不含任何人的工作盘。

| 要找什么 | 入口 |
| --- | --- |
| 开机与使用 | [先读](docs/START.txt) · [桌面手册](docs/GUIDE.md) · [VirtualBox](docs/VBOX.md) · [兼容范围](docs/COMPAT.md) |
| 复测 | [本次整机结果](docs/RESULTS.md) · [判据与开发记录](docs/TESTS.md) · [实测样本](https://github.com/SFGFDSD/Aster-Workshop/tree/main/results/0.10.0) |
| 构建与交付 | [从这里开始](START-HERE.md) · [构建](docs/BUILD.md) · [下载与核验](docs/DELIVERY.md) · [对应源与许可](third-party/README.md) |
| 旧版 | [0.9.0-dev.2](https://github.com/SFGFDSD/Aster/releases/tag/v0.9.0-dev.2) · [0.9.0-dev.1](https://github.com/SFGFDSD/Aster/releases/tag/v0.9.0-dev.1) · [0.8.0](https://github.com/SFGFDSD/Aster/releases/tag/v0.8.0) |
