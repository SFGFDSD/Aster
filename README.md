# Aster 0.9.0-dev.2 · 折芒

**从 BIOS 启动的 x86-64 中文桌面操作系统。** Aster 有自己的内核、驱动和 PrismFS 文件系统。把网页添加到桌面，点图标就能在独立窗口里打开它。

**[下载虚拟机 · 89.9 MB](https://github.com/SFGFDSD/Aster/releases/download/v0.9.0-dev.2/Aster-0.9.0-dev.2-VirtualBox.7z)** · [预览版说明与校验](https://github.com/SFGFDSD/Aster/releases/tag/v0.9.0-dev.2) · [开机步骤](#先开机) · [中文手册](docs/GUIDE.md) · [从 dev.1 迁移](docs/TRANSFER.md#dev1)

[![Aster dev.2 从虚拟硬盘启动后的中文桌面：极光、湖面与帆船，底部是深色任务栏](docs/screenshots/desktop.webp)](docs/screenshots/desktop.webp?raw=true)

*dev.2 中文桌面 · VirtualBox 7.2.22 软件模拟（IEM）· 1280 × 800。点击任意截图可放大。*

## 从文件夹到桌面应用

| 文件管理 · `F2` | 独立网页应用 |
| :---: | :---: |
| [![文件窗口的图标视图：灯廊的三张图片按数字排序，2.jpg 和 10.jpg 被选中](docs/screenshots/files.webp)](docs/screenshots/files.webp?raw=true) | [![重新开机后用独立窗口 Beacon 打开灯廊，三幅风景下方显示上次保存的 FoldJS](docs/screenshots/beacon.webp)](docs/screenshots/beacon.webp?raw=true) |
| 在「灯廊」中框选 `2.jpg` 和 `10.jpg`。切换到图标视图，两张图仍然选中。 | 把「灯廊」添加为应用 `Beacon`。关机再开，仍能读到上次保存的 `FoldJS`。 |

## 从网页复制到便笺

| 浏览器 · `F1` | 便笺 · `F3` |
| :---: | :---: |
| [![在普通测试网页上选中文字并右键，浏览器菜单第一项是复制选中文字](docs/screenshots/context.webp)](docs/screenshots/context.webp?raw=true) | [![便笺里的浅绿色选区跨了两行，从 0123456789 到下一行的 Eng](docs/screenshots/selection.webp)](docs/screenshots/selection.webp?raw=true) |
| 按 `Ctrl+C` 复制，也可以右键点「复制选中文字」。网页有自己的菜单时，优先显示它。 | 按 `Ctrl+V` 粘贴。再从第二行的数字拖到下一行的 `Eng`，就能只复制这段。 |

*操作图为 dev.2 在 QEMU TCG 下的实测截图，已裁切到操作区域。两个离线样例均非空机预装内容。*

## 先开机

试用本版只需 **[下载整机 7z](https://github.com/SFGFDSD/Aster/releases/download/v0.9.0-dev.2/Aster-0.9.0-dev.2-VirtualBox.7z)**。这是开发预览，不是标为 Latest 的稳定版。**Code → Download ZIP** 和 **Source code** 都不能直接开机。

1. 用 7-Zip 把完整的 `Aster-0.9.0-dev.2-VirtualBox.7z` 解压到**新文件夹**，不要覆盖旧版。
2. 打开 VirtualBox 7.x，点 **添加**。进入刚解压的 `Aster-dev2` 文件夹，选 **`Aster.vbox`**。不是 `.vdi`，也不是「新建」。
3. 在左边点 **Aster 0.9.0-dev.2**，点 **启动**。点一下虚拟机画面就能用键鼠，默认按右 Ctrl 退出捕获。

需要启用 VT-x / AMD-V 的 x86-64 主机。先离线试用，保留原压缩包作为干净基准。关机请点客体任务栏的 **Aster → 关机 → 确认**。旧版仍是另一台机器；试用新版不需要装 Git、Python 或编译器。

> **仅供隔离试用。** 不要登录账号、输入密码或使用私人文件。不要启用宿主共享、共享剪贴板、拖放、桥接或直通硬盘。安全隔离未验证，NAT 不能替代隔离。正常关机后独立备份旧机，不要删除旧机或替换它的硬盘。

## dev.2 的变化

- **右键**：浏览器和独立应用都先把右键交给网页。点浏览器右上角的 **…**，选 **添加为应用** 就能创建桌面入口。按 `F1` 仍是普通的多标签浏览器。
- **网站图标**：默认选「自动」，也可以手动挑。支持内嵌 SVG、可读取的网页图标和网络站点的 `/favicon.ico`。拿不到时使用通用图标。从文件窗口直接添加的 HTML 在首次作为应用打开后再尝试取图。
- **英文直输**：去掉了拼音和切换键。按 `F3`，输入 `first.md`，按 `Tab`，直接打 `Hello Aster`。中文仍可显示、选择、粘贴和保存。
- **选择和互贴**：从字上向左或向右拖，按 `Ctrl+C`，在目标处按 `Ctrl+V`。可编辑的文字还可以用 `Ctrl+X` 剪切。网页、地址栏和便笺共用虚拟机内的文字剪贴板。便笺支持跨行选择、`Shift` 加方向键、`Ctrl+Z` 撤销和 `Ctrl+S` 保存。

**已有 dev.1 的数据？** 新机器不会自动读取旧资料。请按 [迁移说明](docs/TRANSFER.md#dev1) 先检查，再从旧机的关机副本把资料复制到另一台 dev.2。

## 试试「灯廊」

上图用的「灯廊」是一个普通网页。要自己试，可按 [构建指南](docs/BUILD.md) 准备环境，在源码根目录运行 `python3 tools/package.py transfer /path/to/empty-dir`，输出目录需要事先创建。解开生成的交换包，再把样例导入新的临时盘：

```sh
# 在解压后的 Transfer 目录内。仅示例；请替换为自己的真实路径。
python3 tools/transfer.py import /path/to/clean/Aster.vdi /path/to/new-vm sample/灯廊 --system docs/SYSTEM.id
```

看到 `OK` 文件后添加 `new-vm/Aster-0.9.vbox`。F2 → 收件箱 → 灯廊：

- 打开「图 片」，从最后一列以右的空白向左拖，再从两行之间拖一次。按 Esc 可撤销尚未松开的框。点列头排序，拖分隔线调宽；空间不够时沿底部横滚。
- 打开 `index.html`，在授权提示中允许该作品目录；Ctrl+D 收藏。回到 F2，右键首页 → **编辑源文件**，Ctrl+F 将 `01` 替换为 `41`，Ctrl+S；F1、F5 对照页面左上角。另开 `second.html`，再 Ctrl+D。Ctrl+Shift+O 可见两条收藏。
- 切回浏览器的「灯廊」首页按 Ctrl+Shift+A，或从文件窗口右键首页 → **添加为应用…**。选「引用作品目录」，命名为 `Beacon`，保留「自动」或手选图标，确认。点桌面应用，输入文字并点网页的「保存」。F1 打开普通浏览器；分别关窗。**应用窗口 Ctrl+L 是来源说明**，并不把它切换成普通浏览器。
- F6 换浅色、调整任务栏和 24 小时制。用客体菜单关机，重开核对设置、收藏、文件和网页内容。移除桌面入口、卸载应用、恢复偏好是不同操作。只在演练副本上试清理。

完整的移动、压缩与回传演练在 [中文手册](docs/GUIDE.md)。建议用独立副本走一遍，再决定是否导入非敏感作品。

## 验证网页能否保存

客体使用盘内的 WebKitGTK，不调用宿主浏览器。独立应用把 **WebKit 原生 IndexedDB** 写到个人卷。它不是文本快照：索引、二进制、附件及 SQLite 日志由引擎处理。每个应用都有自己的数据库目录。普通标签和隐私窗口的站点数据仍是临时的，收藏与会话入口另管。

解开 Transfer 包后，可用 `IndexedDB.html`（回声笺）做[断网冷启动试验](docs/GUIDE.md#回声笺)：添加为应用，保存短句，记下随机编号。关机再开，从同一个桌面图标检查短句与编号。**不用为它打开额外开关，也不用把现有网页改写成系统程序。** 不会自动带回旧版临时数据库、宿主浏览器资料或账号。冷启动前后的实测见 [验收表](docs/TESTS.md)。用例、预算和失败条件见 [COMPAT.md](docs/COMPAT.md)。

## 实测范围

- **VirtualBox 7.2.22**：原配置已登记检查。实际启动的是独立副本，使用 IEM、992 MiB 和 Null 音频，能进入桌面并正常关机。不是默认硬件加速或扬声器听音测试。
- **QEMU TCG**：本地样例测试了文件操作、添加网页应用、关机后读回数据、右键和文字互贴。另有[实际网站测试](docs/TESTS.md)，不代表整站所有功能通过。
- **尚有限制**：整段媒体声音对照和外站连续播放未通过；WebKit 沙箱、系统调用和文件权限隔离未验证。详见 [兼容边界](docs/COMPAT.md)。

## 从哪里继续

[本版源码](https://github.com/SFGFDSD/Aster/tree/v0.9.0-dev.2) · [第三方源档](https://github.com/SFGFDSD/Aster/releases/download/v0.9.0-dev.2/Aster-0.9.0-dev.2-ThirdPartySources.tar) · [全部版本](https://github.com/SFGFDSD/Aster/releases)

标签 `v0.9.0-dev.2` 保留从 dev.1 接续的 14 次开发提交，指向验收源码 `181a6ea`。分支在此之后只改动 `README.md` 和 `docs/screenshots/`。第三方源档 TAR 含清单中的 368 件源文件、lwIP 和说明，不含内部核验的历史签名索引。

| 要做的事 | 对应文件 |
|---|---|
| 首次安装、VM 报错、无网或无声 | [快速上手](docs/START.txt) · [VirtualBox 核对单](docs/VBOX.md) |
| 操作、键位、输入、文件、浏览器、网页应用 | [中文手册](docs/GUIDE.md) · [兼容性和边界](docs/COMPAT.md) |
| 旧盘迁移、只读检查、救援、回退 | [交换与迁移](docs/TRANSFER.md) · [0.8 基线](docs/BASELINE.md) |
| 个人卷为何是 512 MiB 而非整盘大小 | [PrismFS 2 与 ABI](docs/PRISM.md) |
| 在新的 WORK 编译、生成镜像、运行测试 | [构建](docs/BUILD.md) · [验收表](docs/TESTS.md) |
| 盘内文件、组件归属、许可和对应源包 | [固定区文件](docs/CONTENTS.tsv) · [第三方说明](third-party/README.md) |
| 核验完整附件、准备本地提交及发布审查 | [交付与发布门槛](docs/DELIVERY.md) |

不要将测试盘、个人卷、快照或录屏提交到仓库。保留可回退的 `v0.8.0` 和 `v0.9.0-dev.1`。校验和能发现文件差异，不能证明来源可信或网站安全。
