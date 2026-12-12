# Aster 0.8

**从 BIOS 启动的实验性 x86-64 桌面操作系统。** Aster 有自己的引导器、内核、驱动、PrismFS 文件系统和中文桌面。它用部分 Linux x86-64 用户态 ABI 运行 WebKitGTK、GTK 与 GStreamer 等组件，启动盘不包含 Linux 内核。

[启动指南](docs/START.txt) · [从源码构建](docs/BUILD.md) · [VirtualBox 实测](docs/VBOX.md) · [回归测试](docs/TESTS.md) · [数据恢复](docs/PRISM.md) · [第三方组件](third-party/README.md)

![Aster 在 VirtualBox 7.2.22 内从硬盘启动后的中文桌面](docs/screenshots/desktop.png)

*VirtualBox 7.2.22 软件仿真下的桌面实测截图，1280 × 800。*

## 启动虚拟机

若本仓库已提供预编译版本，在仓库的 **Releases → Assets** 下找 `Aster-0.8-VirtualBox.7z`。**Code → Download ZIP** 和 Release 自动附带的 **Source code** 都是源代码，不是可启动磁盘。如果没有镜像附件，可以[自行构建](docs/BUILD.md)。

1. 使用已开启 Intel VT-x 或 AMD-V 的 x86-64 电脑，安装 VirtualBox 7.x。给虚拟机目录预留至少 1 GiB 磁盘空间。
2. 把 `.7z` **完整解压**到可写目录，保留 `Aster.vbox` 和 `Aster.vdi` 的相对位置。
3. 在 VirtualBox 管理器里选择 **添加 / 打开已有虚拟机**，选中 `Aster/Aster.vbox` 并启动。无需 ISO，也不使用「导入虚拟电脑」。默认使用 BIOS、1 个 CPU、2048 MiB 内存、PIIX4 IDE、VBoxVGA、PS/2、82540EM NAT 和 ICH AC97。
4. 点击画面捕获键鼠，使用左 Ctrl 操作，默认右 Ctrl 释放。按 `F4` 打开放映室，等首帧出现后点中央播放。按 `F6` 可查看音量和网络状态。

> [!WARNING]
> 这是实验系统，网页沙箱未启用，系统调用检查和进程隔离还不完善。建议首次启动先断开虚拟网线。只在隔离的虚拟机里试用；不要登录账号、输入密码、保存私人文件、启用宿主共享或写入实体硬盘。

## 可以试什么

| 放映室 · `F4` | 星板 · `Ctrl+B` |
| :---: | :---: |
| [![本地短片 Orbit 播放画面](docs/screenshots/orbit.png)](docs/screenshots/orbit.png) | [![冷启动后读回星板任务](docs/screenshots/board.png)](docs/screenshots/board.png) |
| 16 秒原创 H.264 / AAC 短片，支持暂停、定位和静音 | 本地 Web 应用，任务写入 PrismFS，重启后可恢复 |

*上面两张是 QEMU TCG 的实测截图。点击图片可查看原尺寸。*

- **便笺与文件**：`F3` → 输入 `First` → `Tab` → 输入 `Hello Aster` → `Ctrl+S`。从电源菜单关机，重新开机按 `F2` 检查 `First.txt`。当前支持中文显示，键盘为美式布局，没有中文输入法。
- **浏览器**：`F1` 打开浏览器，`Ctrl+L` 输入网址，`Ctrl+T` 创建标签，`Ctrl+D` 保存快速书签。网页由 WebKitGTK 渲染。
- **联网视频**：`F8` 导航到 B 站原网页，等播放器就绪后手动点击播放。盘中没有预置站点视频。站点、网络和播放性能可能变化，不能保证连续同步观看。
- **帮助和诊断**：`F10` 查看帮助；`F9` 切换串口媒体采样。日志可能包含网址，公开前请先检查。

## 实测范围

| 环境 | 已观察到的结果 | 重要限制 |
| --- | --- | --- |
| VirtualBox 7.2.22 / IEM | 从 BIOS 进入中文桌面，DHCP 获得地址，播放本地短片，正常关机。AC97 设备读出 766,976 个立体声帧，采样与盘内配乐吻合。 | 测试副本使用 Null 后端，播放时虚拟时钟为 5%。进度到 16 秒时画面还在第 12 秒。不是硬件加速或扬声器实测。 |
| VirtualBox / 独立测试盘 | 同一内核向宿主 ALSA 文件插件输出了 115,200 个双声道测试帧，与预期波形逐样本一致。 | 无桌面、无影片的单独测试，不与上一行合并。 |
| QEMU TCG | HTTPS 页面、本地音视频、便笺、任务、音量和书签冷启恢复。B 站原页出现过不同视频画面及非零音频输出。 | 联网视频需要手动干预，记录到停帧和长静音。 |
| PrismFS 临时盘 | 两代文档写入、冷启、较新一代损坏时回退、离线导出及拒绝覆盖。 | 个人文档区每代约 16 MiB、最多 96 项。双区不能代替备份。 |

测量方式、虚拟机配置差异和复测步骤见 [VirtualBox 记录](docs/VBOX.md) 与 [测试报告](docs/TESTS.md)。报告引用的历史证据包不是编译依赖。

## 阅读与构建

| 路径 | 内容 |
| --- | --- |
| [`kernel/boot.asm`](kernel/boot.asm) · [`kernel/entry.asm`](kernel/entry.asm) | BIOS 读盘、VBE、长模式、中断和系统调用入口 |
| [`kernel/`](kernel/) · [`api.h`](api.h) | 物理与虚拟内存、ELF64、调度、文件、设备、网络及原生应用接口 |
| [`apps/`](apps/) | 桌面与窗口、文件管理器、便笺、键盘映射、浏览器外壳、星板和声卡插件 |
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

- [原版 `.7z` 的 SHA-256](docs/RELEASE.sha256) · [首次登记前的 VDI 与配置校验值](docs/IMAGE.sha256) · [固定系统区指纹](docs/SYSTEM.id) · [盘内文件清单](docs/CONTENTS.tsv)。这些是完整性校验，不是数字签名。
- 本仓库包含 Aster 项目源码和 lwIP，不包含整块 VDI、全部 Debian 组件源码或用户数据。第三方组件各自适用其原许可，详见[版本及许可说明](third-party/README.md)。不要把仓库可见性当成对全部代码及镜像的统一授权。
