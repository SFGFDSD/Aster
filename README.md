# Aster 0.10.1 · 折芒

**鼠标能自由进出，黑箭头也看得见了。** 在「显示与主机」里开启或关闭共享文字，Aster 现在会记住你的选择。

**[下载 VirtualBox 整机 · 89.93 MB](https://github.com/SFGFDSD/Aster/releases/download/v0.10.1/Aster-0.10.1-VirtualBox.7z)**　·　[发行页](https://github.com/SFGFDSD/Aster/releases/tag/v0.10.1)　·　[图解 PDF](https://github.com/SFGFDSD/Aster/releases/download/v0.10.1/Aster-0.10.1-Guide.pdf)　·　[离线上手页](https://github.com/SFGFDSD/Aster/releases/download/v0.10.1/Aster-0.10.1-QuickStart.html)　·　[实测记录](docs/RESULTS.md)

[![Aster 0.10.1 全屏，极光与帆船，白边黑箭头在帆船的右侧](docs/screenshots/full-101.webp)](docs/screenshots/full-101.webp?raw=true)

*VirtualBox 7.2.22 · Linux / Qt / IEM，按 Host + F 后读回的 1920 × 1200 客体画面。点图放大。*

Aster 是能从虚拟硬盘启动的 x86-64 中文桌面。内核、设备驱动、PrismFS 和桌面由本工程实现，浏览与媒体使用 WebKitGTK、GStreamer 等组件。**开发预览**：WebKit 进程沙箱未开启，NAT 不等于安全隔离。请用测试环境，不登录、不复制敏感信息，不把虚拟机当作唯一备份。

## 第一次开机

1. 在开启硬件虚拟化的 x86-64 电脑上准备 VirtualBox 7.x。只需 **[Aster-0.10.1-VirtualBox.7z](https://github.com/SFGFDSD/Aster/releases/download/v0.10.1/Aster-0.10.1-VirtualBox.7z)**。无需源码、旧盘或增强功能光盘。
2. 旧机正常关机并完整备份。把新文件解到**新目录**，保留未启动的原件。在 VirtualBox 管理器点 **添加**，选可写副本中的 `Aster-0.10.1/Aster.vbox`。不用建空机，不是导入 OVA，**不要拿新盘换掉旧盘**。
3. 保持 BIOS、单屏 VBoxVGA、64 MiB 显存、3D 关闭、2 GiB 内存。初次先断开虚拟网线，启动 **Aster 0.10.1**。用完在客体左下角点 **Aster → 关机**，等管理器显示「已关闭」。

<details><summary>校验下载件 · PowerShell 与 SHA-256</summary>

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath '.\Aster-0.10.1-VirtualBox.7z'
```

`Aster-0.10.1-VirtualBox.7z` · 89,928,245 字节

```text
7ce2e5985abb1a5488a6eb0085d8c2231fff22f4e4cb1e687393a583bb71bde8
```

[发行附件校验表](https://github.com/SFGFDSD/Aster/releases/download/v0.10.1/Aster-0.10.1-SHA256SUMS) 用于下载件；目录里的 `SHA256SUMS` 是给原始 `.vdi` 和 `.vbox` 的，登记和使用后文件会改变。GitHub 自动生成的 Source code 和 Code → Download ZIP 都不能开机。

</details>

## 在同一点，点开同一个文件夹

| 0.10.0 · 有悬停，没箭头 | 0.10.1 · 尖端指向文件图标 |
| :---: | :---: |
| ![旧版只有橙色文件夹](docs/screenshots/pointer-100.png) | [![新版同一点显示白边黑箭头](docs/screenshots/pointer-101.png)](docs/screenshots/pointer-frame.png?raw=true) |

两版都能点开文件，但旧版把「能收到绝对坐标」当成了「主机会显示指针」。这两张图取自独立启动的真实客体，均停在 **(55, 139)**，裁同一块，放大四倍。原始区域正好差箭头的 **150 个着色像素**。点右图看[原始帧](docs/screenshots/pointer-frame.png)。

- 新版仍用 VirtualBox 定位，由 Aster 在画面内绘制白边黑箭头。移出窗口无需按右 Ctrl，移回来就能继续点。无需为此禁用鼠标集成。
- 拖 VirtualBox 外边框，用左 `Ctrl + Alt + D` 看实际尺寸。`Host + F` 进出整机全屏；`F11` 只切网页全屏。左 `Ctrl + Alt + 0` 固定回 1280 × 800，点「恢复跟随」重新自动调整。Windows 上 Host 键通常是右 Ctrl，以状态栏为准。

## 共享文字，第一次开两边

| Aster 开关已开，点它可关闭 | 冷启动后没进设置，粘贴两行再续写 |
| :---: | :---: |
| [![显示与主机，已集成，客体就绪](docs/screenshots/shared-101.webp)](docs/screenshots/shared-101.webp?raw=true) | [![便笺 round.txt 有三行，状态栏为 39 B](docs/screenshots/return-101.webp)](docs/screenshots/return-101.webp?raw=true) |

1. **新机默认关**。在可信测试机上把宿主剪贴板换成无敏感内容的文字。VirtualBox → **设备 → 共享剪贴板 → 双向**，不要开文件传输。Aster → 左 `Ctrl + Alt + D` → **开启共享**。
2. 正常关机，启动同一台机器。不必再进设置。在宿主复制两行中英文，Aster 按 `F3`，输入 `try.txt`，按 `Tab` 进入正文后粘贴。另起一行，写 `back 7`，全选复制，回宿主空白文档粘贴核对。
3. 不再需要时点 **关闭共享**，下次仍关。[看关机再启动后的画面](docs/screenshots/reboot-101.webp)。也可在 VirtualBox 禁用；**主机方向始终由主机控制**。「客体就绪」不代表对方允许传输。

只在偏好里保存开关，不存剪贴板文字。开机时主机可能重新发送当前内容。关闭不会删除已粘贴的文档或主机历史。双方开启时都可能读取文字；请勿复制密码或验证码。全局还原偏好会关闭共享。若关闭未保存，请在 **VirtualBox 禁用** 后排查存储。

## 从 0.10.0 更新

| 目的 | 需要什么 |
| --- | --- |
| 只想试新版 | 直接打开新空机，旧机不动。 |
| 带上旧资料 | 旧机完整备份、正常关机后的独立完整克隆、新版未启动的空盘、[Transfer.zip](https://github.com/SFGFDSD/Aster/releases/download/v0.10.1/Aster-0.10.1-Transfer.zip)。按 [upgrade-0.10.0](docs/TRANSFER.md#from100) 先 `--plan`，再输出到另一个新目录。旧版临时开启不视为长期授权，首次仍关。 |
| 已有原版 0.10.0 安装包，想少下点 | 重新解出从未启动的 **0.10.0 原始空盘**，用 [小增量](https://github.com/SFGFDSD/Aster/releases/download/v0.10.1/Aster-0.10.1-From-0.10.0.xz) 和 Transfer 重组空机。见[第 5 节](docs/TRANSFER.md)。**不是个人盘补丁，不带资料。** |

有快照时不要拿父盘代替当前状态。要回退，先另存新资料，关掉新机，开原机；新旧资料不会自动合并。[从 dev.2 迁移](docs/TRANSFER.md#dev2) · [备份与恢复](docs/TRANSFER.md)

## 实测与范围

- 本次重点是集成指针、拖窗与全屏、文字共享开与关的冷启动和旧盘升级。[具体结果和例外](docs/RESULTS.md) · [可重复的步骤](docs/TESTS.md)。VirtualBox 窗口测试使用 Linux、独立 X11、IEM 软件执行、992 MiB、Null 音频和断线的副本，**不是** Windows 默认硬件加速配置或扬声器验收。
- 网页多选、本地片与浏览器剪切等原有功能见[联动手册](docs/FOLD.md)和[上版实测](https://github.com/SFGFDSD/Aster/blob/v0.10.0/docs/RESULTS.md)。上版软件执行中网页剪切有一次约 49 秒才回到宿主；上版 QEMU 有一次测试副本只读启动，复查九次未复现，原因未定。不要连续提交或把剪贴板当备份。遇存储警告先停写，保留原盘。

| 继续阅读 | 入口 |
| --- | --- |
| 安装与使用 | [先读](docs/START.txt) · [桌面](docs/GUIDE.md) · [VirtualBox](docs/VBOX.md) · [兼容范围](docs/COMPAT.md) |
| 代码和数据 | [从这里开始](START-HERE.md) · [构建](docs/BUILD.md) · [PrismFS 2](docs/PRISM.md) · [回归测试](tests/) |
| 交付与复核 | [附件用途与核验](docs/DELIVERY.md) · [组件许可与对应源码](third-party/README.md) · [上版实验材料与教程](https://github.com/SFGFDSD/Aster-Workshop) |
| 历史发行 | [0.10.0](https://github.com/SFGFDSD/Aster/releases/tag/v0.10.0) · [0.9.0-dev.2](https://github.com/SFGFDSD/Aster/releases/tag/v0.9.0-dev.2) · [0.9.0-dev.1](https://github.com/SFGFDSD/Aster/releases/tag/v0.9.0-dev.1) · [0.8.0](https://github.com/SFGFDSD/Aster/releases/tag/v0.8.0) |
