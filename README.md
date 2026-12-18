# Aster 0.12.2 · 夜航

**从 BIOS 启动的实验性 x86-64 中文桌面操作系统。** Aster 有自己的引导器、内核、驱动、PrismFS 文件系统和中文桌面。它用部分 Linux x86-64 用户态 ABI 运行 WebKitGTK、GTK 与 GStreamer 等组件，启动盘不包含 Linux 内核。网页由 WebKitGTK 渲染，媒体播放使用 GStreamer 等组件，原生桌面不依赖浏览器来显示。

[启动指南](docs/START.txt) · [从源码构建](docs/BUILD.md) · [VirtualBox 实测](docs/VBOX.md) · [回归测试](docs/TESTS.md) · [数据恢复](docs/PRISM.md) · [第三方组件](third-party/README.md) · [教程工坊](https://github.com/SFGFDSD/Aster-Workshop)

![Aster 在 VirtualBox 内从硬盘启动后的夜航黑中文桌面](docs/screenshots/desktop-120.webp)

*VirtualBox 内的桌面实测截图，1280 × 800。*

## 启动虚拟机

若本仓库已提供预编译版本，在仓库的 **Releases → Assets** 下找 `Aster-0.12.2-VirtualBox.7z`。**Code → Download ZIP** 和 Release 自动附带的 **Source code** 都是源代码，不是可启动磁盘。如果没有镜像附件，可以[自行构建](docs/BUILD.md)。

1. 使用已开启 Intel VT-x 或 AMD-V 的 x86-64 电脑，安装 VirtualBox 7.x。给虚拟机目录预留至少 1 GiB 磁盘空间。
2. 把 `.7z` **完整解压**到可写目录，保留 `Aster.vbox` 和 `Aster.vdi` 的相对位置。
3. 在 VirtualBox 管理器里选择 **添加 / 打开已有虚拟机**，选中 `Aster/Aster.vbox` 并启动。无需 ISO，也不使用「导入虚拟电脑」。默认使用 BIOS、1 个 CPU、2048 MiB 内存、PIIX4 IDE、VBoxVGA、PS/2、82540EM NAT 和 ICH AC97，网线默认已连接。
4. 点击画面捕获键鼠，使用左 Ctrl 操作，默认右 Ctrl 释放。按 `F4` 打开放映室，等首帧出现后点中央播放。按 `F6` 可打开设置，查看音量、网络和外观。

> [!WARNING]
> 这是实验系统，网页沙箱未启用，系统调用检查和进程隔离还不完善。建议首次启动先断开虚拟网线。只在隔离的虚拟机里试用；不要登录账号、输入密码、保存私人文件、启用宿主共享或写入实体硬盘。

## 可以试什么

| 启动台 · `Ctrl+Esc` | 外观设置 · `F6` |
| :---: | :---: |
| [![启动台与系统工具](docs/screenshots/launcher-120.webp)](docs/screenshots/launcher-120.webp) | [![设置中的外观页与 12 套预设主题](docs/screenshots/settings-120.webp)](docs/screenshots/settings-120.webp) |
| 启动台可搜索应用、固定常用入口，从这里重启或关机 | 12 套预设主题、12 组图标、壁纸、侧栏布局和组合可自由混搭 |

*上面两张是客体实测截图，点击图片可查看原尺寸。*

- **便笺与文件**：`F3` → 输入 `first.md` → `Tab` → 输入 `Hello Aster` → `Ctrl+S`。从电源菜单关机，重新开机按 `F2` 检查 `first.md`。当前支持中文显示，键盘为美式布局，没有中文输入法。
- **浏览器**：`F1` 打开浏览器，`Ctrl+L` 输入网址，`Ctrl+T` 创建标签，`Ctrl+D` 保存快速书签，`Ctrl+Shift+N` 打开隐私窗口，`Ctrl+Shift+A` 把当前网页添加为独立应用。网页由 WebKitGTK 渲染，普通网页的 Cookie、LocalStorage、IndexedDB 默认跨关机保存。
- **星板与本地影片**：`Ctrl+B` 打开星板，任务写入 PrismFS，重启后可恢复。`F4` 放映室播放内置短片 Orbit，支持暂停、定位和静音。
- **联网视频**：`F8` 导航到 B 站原网页，等播放器就绪后手动点击播放。盘中没有预置站点视频。站点、网络和播放性能可能变化，不能保证连续同步观看。
- **外观**：夜航黑默认使用「湖光立体」图标，也可切换回「轻彩 · 首版」或其他风格。哔哩哔哩在各套图标风格中有配套样式。窄侧栏、宽侧栏均支持放在左边或右边。
- **帮助和诊断**：`F10` 查看帮助；`F9` 切换串口媒体采样。日志可能包含网址，公开前请先检查。

## 实测范围

| 环境 | 已观察到的结果 | 备注 |
| --- | --- | --- |
| VirtualBox 7.x | 从 BIOS 进入中文桌面，DHCP 获得地址，播放本地短片，便笺保存后冷读，正常关机。 | 软件执行与模拟设备，不是硬件加速或扬声器实测。 |
| QEMU TCG | HTTPS 页面、本地音视频、便笺、星板、书签冷启恢复；合成站点写入后重读一致。 | 联网视频需要手动干预，记录到停帧和长静音。 |
| PrismFS 独立盘 | 两代文档写入、冷启、较新一代损坏时回退、离线导出及拒绝覆盖。 | 个人卷每代最多 512 MiB、4096 项；双区不能代替备份。 |

测量方式、虚拟机配置差异和复测步骤见 [VirtualBox 记录](docs/VBOX.md) 与 [测试报告](docs/TESTS.md)。报告引用的历史证据包不是编译依赖。

## 阅读与构建

| 路径 | 内容 |
| --- | --- |
| [`kernel/boot.asm`](kernel/boot.asm) · [`kernel/entry.asm`](kernel/entry.asm) | BIOS 读盘、VBE、长模式、中断和系统调用入口 |
| [`kernel/`](kernel/) · [`api.h`](api.h) | 物理与虚拟内存、ELF64、调度、文件、设备、网络及原生应用接口 |
| [`apps/`](apps/) | 桌面与窗口、文件管理器、便笺、浏览器外壳、星板、外观、设置和声卡插件 |
| [`tools/`](tools/) · [`tests/`](tests/) | 编译、生成媒体、组装 VDI、离线检查、文件导出和回归测试 |
| [`third-party/`](third-party/) | lwIP 源码、第三方许可声明、版本和来源索引 |

开发环境为 Debian 13 amd64。请先按 [BUILD.md](docs/BUILD.md) 安装依赖，在独立目录构建：

```bash
export WORK="$(mktemp -d /var/tmp/aster.XXXXXXXX)"
bash tools/build.sh all
python3 tools/verify.py "$WORK/Aster.vdi" --clean --vm "$WORK/Aster.vbox" --system "$WORK/SYSTEM.id"
```

输出位于 `$WORK`，避免覆盖保存过个人数据的盘。只做内核回归时可以改用 `bash tools/build.sh kernel`，再运行 `python3 tests/prism.py "$WORK/kernel.bin"`。

## 文件与许可

- [发行说明](https://github.com/SFGFDSD/Aster/releases/tag/v0.12.2) · [首次登记前的 VDI 与配置校验值](docs/IMAGE.sha256) · [固定系统区指纹](docs/SYSTEM.id) · [盘内文件清单](docs/CONTENTS.tsv)。这些是完整性校验，不是数字签名。
- 本仓库包含 Aster 项目源码和 lwIP，不包含整块 VDI、全部 Debian 组件源码或用户数据。第三方组件各自适用其原许可，详见[版本及许可说明](third-party/README.md)。不要把仓库可见性当成对全部代码及镜像的统一授权。
