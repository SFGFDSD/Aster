# 起点 · 0.8 不在原地升级

参考：`SFGFDSD/Aster` main，`v0.8.0` (`cd46c7601fb326d87732130593d1d2075f2c3ea9`)。原版干净压缩包 `Aster-0.8-VirtualBox.7z` SHA-256 `9faf6a15e597025acd82bcb95a5b853352d80bd7cfe63ec518d227cd57a06263`；解压出的 **未登记、未启动** `Aster.vdi` 为 `f52ea6d1031cbbbd65ebb5f333d9c94f8ecf7a00469f1fecce12b650083a7d02`。登记、克隆、写入后不可再比整盘哈希。`docs/BASE08.id` 是旧盘前 601,448 个逻辑扇区的 SHA-256。

* 保留 BIOS、长模式、原生内核/驱动、Prism、WebKitGTK、GStreamer、星板及 AC97 路径。0.8 有真实浏览器、文件持久化，不是网页模拟或空白起点。0.8 的用户区两个 bank 各 32,768 扇区，扣掉头、96 条记录和对齐，单代 16,723,968 B；不是两倍容量。0.8 读入全卷、重写整代，utimensat 报成功但未保存时间；文件窗口、桌面入口和标签数受固定槽限制，快速书签只保存一个 URL。此处行为边界来自源码核对，不能当旧版 UI 实测。
* 实验室在分离目录重新编译旧内核与应用，对只读发布盘的副本运行 0.8 原有 CLI/客体基线。旧内核小盘写 96 项、重启复查；原镜像副本两次文档保存后冷读，分别模拟头和正文错误，均可选回第一代。另用无隐私的合成 UI 输入建立 `one.txt=first`、`two.txt=second` 两代盘作为真实升级样本。没有把旧源码重建产物等同于旧版发布盘。
* 重跑旧基线：在独立目录取上述标签的 `tools/`、`tests/`、Makefile 与源码，按该版本的 `docs/BUILD.md` 建新 WORK，运行其 `python3 tests/prism.py "$WORK/kernel.bin"` 和 `python3 tests/desktop.py CLEAN08.vdi NEW_DIR`。保留旧版本的源码和旧盘，勿把 0.9 内核写入旧盘。0.9 所带 `tests/export.py` 仍专用于**两代有效 v1、最新一代有文件**的旧测试盘，不使用个人数据。
* 0.8 原有 VirtualBox IEM 与网络影片证据不代表本版。多窗口资源原型逐版演进；最终版 Loop、离线与网络记录单独列入测试报告。
