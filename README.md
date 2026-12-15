# Aster 0.12.0-dev.1 · 夜航

> **STOP-SHIP · 这批整机不交付。** VirtualBox 独立前端仍闪黑。合并版四次切换中三次采到全黑，上一批为四次。[现场与复测](docs/DISPLAY.md) · [交付边界](docs/DELIVERY.md)。下文只作隔离开发和复测说明，不要替换旧机。

独立 x86-64 图形系统的开发预览。基于 [0.11.0](https://github.com/SFGFDSD/Aster/releases/tag/v0.11.0) 开新机，不是旧机补丁，也没有发布。优先看真实大小的文字和夜航背景；再试浏览器原生面板里的配色、Dark Reader、过滤、阅读排版和 UA。使用 MiSans 字体，新增嵌入材料有独立许可。

**只看实测，不用开机。** 同批的 `Aster-0.12.0-dev.1-实机对照.html` 可以断网打开。先在「原像素 1:1」下读两分钟，点「看整帧」切回旧版对比，再到「切屏」查看失败窗口。完整源码根目录下可用 `python3 -I -B tests/verify_records.py` 核表，用 `python3 -B tests/hold.py` 核对停止打包；两条命令都不启动虚拟机。

- [备份与隔离](START-HERE.md) · [本版使用说明与复测入口](docs/DEV12.md) · [实测与限制](docs/RESULTS.md)
- [桌面与作品](docs/GUIDE.md) · [显示与主机](docs/FOLD.md) · [网站资料](docs/SITES.md) · [离线交换](docs/TRANSFER.md)
- [源码构建](docs/BUILD.md) · [系统目录](docs/CONTENTS.tsv) · [交付核对](docs/DELIVERY.md) · [来源与许可](third-party/README.md)

仅在隔离环境用合成资料。WebKit 进程沙箱未启用，禁止输入敏感信息；不要替换任何旧 VM。项目不是面向日常上网的安全系统。实际测过与未测的项目分开列在实测记录，旧测试脚本和参考截屏不作为新结果。
