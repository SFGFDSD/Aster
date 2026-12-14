# Aster 0.11.0 · 夜航

**[下载 VirtualBox 整机 · 91.76 MB](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-VirtualBox.7z)**　·　[图文手册](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-QuickStart.html)　·　[校验表](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-SHA256SUMS)　·　[发行页](https://github.com/SFGFDSD/Aster/releases/tag/v0.11.0)　·　[工坊书架](https://github.com/SFGFDSD/Aster-Workshop/tree/preview/v0.11.0)

**独立新装**　[第一次开机](START-HERE.md) · [变化](docs/CHANGES.md) · [实测记录](docs/RESULTS.md) · [构建](docs/BUILD.md) · [回退](docs/TRANSFER.md)

[![夜航黑桌面：海湾、月牙与帆船，左下角星标已获得键盘焦点](docs/screenshots/night-110.webp)](docs/screenshots/night-110.webp)

*1280 × 800 客体帧。这里只是截图，开机用 `Aster-0.11.0-VirtualBox.7z` 中的 `.vbox`。*

Aster 是从虚拟硬盘引导的 x86-64 中文桌面。内核、驱动、PrismFS、窗口和桌面由本工程实现；网页交给 WebKitGTK，媒体用 GStreamer 等组件。**原生桌面不依赖浏览器来显示。** 本批以 0.10.1 为开发起点，使用新机和新的个人卷，不升级旧机。

> 本版供隔离试用，不宜作为日常浏览器。未启用 WebKit 进程沙箱。只用无敏感测试资料，不登录、不放唯一副本、不用真实聊天试清理。旧机需先正常关机并完整备份。

## 第一次开机

1. 只需下载 [整机 7z](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-VirtualBox.7z)。对照[附件校验表](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-SHA256SUMS)，完整解压到新目录。另留一份从未启动的原件。**不要替换旧机的盘**。源码 ZIP、交换包和离线说明都不能开机。
2. x86-64 主机启用硬件虚拟化，VirtualBox 7.x → **添加** → 选可写副本 `Aster-0.11.0/Aster.vbox`。开始时先断开虚拟网线；保留 BIOS、1 CPU、2 GiB 内存、IDE、VBoxVGA、64 MiB 显存、单屏、3D 关闭。无须增强功能光盘。
3. 启动 **Aster 0.11.0**。`F3` 打开便笺，填 `first.md`，Tab 后写几行，Ctrl+S 保存。点左下星标 → 关机 → 确认，等状态「已关闭」。重开，`F2` 查找文件，核对正文。不要用保存虚拟机状态代替冷启动。

<details>
<summary>核对整机下载：91,756,076 字节 · SHA-256</summary>

在下载目录用 PowerShell 执行 `Get-FileHash .\Aster-0.11.0-VirtualBox.7z -Algorithm SHA256`。结果应为：

```text
0379568014618898fc7bbc724383464aa8e1eab14f66e45ce39a9ce1fbb9a9da
```

这是 7z 本身的校验值，不是解压后 VDI 的哈希。若不符，请不要启动。

</details>

## 从夜航黑开始

| 想试新外观 | 想保留站点资料 |
|---|---|
| [![12 套预设和当前项](docs/screenshots/looks-110.webp)](docs/screenshots/looks-110.webp) | [![当前 HTTPS 样例：本地键、缓存与工作线程](docs/screenshots/page-110.webp)](docs/screenshots/page-110.webp) |
| F6 → 外观。B 夜航黑默认。12 预设、12 图标组、10 壁纸或自选图片、6 栏和 6 种启动台可混搭。应用才换开机外观，Esc 撤销预览。 | F1 普通 HTTP(S) 页面默认保存，无需安装。隐私窗口临时，独立应用按身份分区。地址左侧看当前站，F6 → 网站资料看全部。 |

[![蓝图的宽侧栏与组合页](docs/screenshots/styles-110.webp)](docs/screenshots/styles-110.webp)

*蓝图与已保存搭配。背景、侧栏宽度、窗口可用区域和命中一起变化。还原外观回到 B，不重置搜索引擎、共享、资料或权限。*

## 清理前先看范围

| 确认的是 `item-09` | 回读核对相同标识：18 → 17 |
|---|---|
| [![只删除一个键，名称标识 fba8c95353](docs/screenshots/confirm-110.webp)](docs/screenshots/confirm-110.webp) | [![单项回读记录，列出分类总数的变化](docs/screenshots/details-110.webp)](docs/screenshots/details-110.webp) |

此例来自两个同源标签的合成实验。页面可以再写，删除本机数据不等于清空云端历史。共享域 Cookie 不按端口分开；IDB 只能按库移除。清单不完整时停用删除，遇到占用要等连接关闭再核对。[数据作用域与权限](docs/SITES.md) · [查看权限页实拍](docs/screenshots/rules-110.webp)

## 常用按键

| 动作 | 方法 |
|---|---|
| 启动台与设置 | Ctrl+Esc 开合，Ctrl+Alt+S 聚焦星标；F6 设置，F10 速查 |
| 窗口与文字 | 标题栏双击最大化/还原；短字段双击全选，正文默认选词段，Ctrl+A 整篇 |
| 浏览网页 | Ctrl+L 地址，Ctrl+T 新起始页，Ctrl+Shift+N 隐私窗，Ctrl+J 下载，F11 网页全屏 |
| 主机联动 | 左 Ctrl+Alt+D 查看显示与共享，左 Ctrl+Alt+0 固定回 1280×800。Host+F 是整机全屏。共享纯文字两端默认关。 |

## 浏览器里的三个变化

- **复制后再点右键。** 网页接管菜单时，浏览器不再叠出第二层；未接管的链接、选区和编辑框仍有后备菜单。原报告者在这份整机上复测，确认此前复制文字后叠菜单的问题已解决。实验室七次接管回放中，浏览器菜单出现零次；旧版的偶发现象未能在实验室稳定重现。
- **链接开到正确的地方。** 右键在新标签、新窗口或隐私窗口打开链接，会保留完整路径、参数和锚点。单独按 Ctrl+T 仍打开起始页。
- **看见下载结果。** 网页桌面下载与编辑器导出都支持前台操作后的异步文件。Ctrl+J 查记录，F2 查客体中的文件，不是直接写到宿主机。

## 已测范围

发行整机沿用试用时同一份 7z。成品解包后用离线副本做了七次开关机：便笺保存后冷读、灯廊编辑和回传、回声笺的 IndexedDB 记录重开后比对，均正常关机。发件箱 14 项与整卷 76 项分别核对。整机内的「候选」字样和[分项记录](docs/RESULTS.md)保留制盘时的测试范围，右键的实际复测结论见上文。

新标签丢链接有旧版复现、定位和修复后对照。两条 17 B 导出路径核对了实际客体文件。普通浏览已做写入、刷新、关窗、冷启动、配额及错误路径检查。**未复现约 50 条历史时的卡死，不等于已修复**。存储防回收未获授，线上账号残留原因未知。TestTube 有掉帧和未通过的 480p 路径。Linux 的软件执行测试不代替 Windows、硬件虚拟化或扬声器实测。

[使用手册](docs/GUIDE.md) · [分辨率、文字与多选](docs/FOLD.md) · [主机复核](docs/VBOX.md) · [兼容性](docs/COMPAT.md) · [测试步骤](docs/TESTS.md) · [格式与提交](docs/PRISM.md) · [核验与交接](docs/DELIVERY.md) · [第三方组件](third-party/README.md)
