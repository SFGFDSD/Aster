# 第三方组件与分发说明

Aster 有自己的引导器、内核、驱动、PrismFS 和桌面。网络协议栈、图形库、浏览器与解码器等使用了已有项目。本目录保留构建输入、版本记录与许可文本。

| 文件 | 作用 |
| --- | --- |
| [`lwip_2.2.1+dfsg1.orig.tar.xz`](lwip_2.2.1+dfsg1.orig.tar.xz) | 内核构建用的 lwIP 源码。构建脚本先核验 SHA-256，再解开并编译。 |
| [`lwIP-COPYING.txt`](lwIP-COPYING.txt) | lwIP 的许可与版权声明。 |
| [`packages.tsv`](packages.tsv) | 参考盘的组件、版本、对应源包和源版本、来源索引。 |
| [`files.tsv`](files.tsv) | 盘内运行库路径到组件的映射。 |
| [`NOTICES.txt.xz`](NOTICES.txt.xz) | 本次运行库的版权与许可文本汇编；组装镜像时解开为 `/system/ThirdParty.txt`。 |

**仓库中的两个 `.xz` 文件是构建输入，不要删除或替换成下载链接。** 在有 `xz` 的系统上，可以从仓库根目录运行：

```sh
xz -t third-party/*.xz
xz -dc third-party/NOTICES.txt.xz | less
```

## 源码与磁盘不是同一组内容

- 仓库没有打包全部 Debian 组件源码、Mesa 源码或虚拟硬盘。构建中部分动态库和工具来自 Debian，Mesa 单独构建。下载与重新链接步骤见 [BUILD.md](../docs/BUILD.md)。
- WebKitGTK、GStreamer、GTK、glibc、Mesa、lwIP、解码器、字体及其他部分各有其许可。`apps/sound.c` 的 GStreamer 插件元数据标有 `LGPL`，不等于整个项目采用这一许可证。本页不替项目选择统一许可证，也不更改任何组件的许可条款。
- 分发二进制磁盘前，请按实际构建内容核对每个组件的条件。保留版权及许可声明；根据适用条款提供所需的对应源码、构建及重新链接材料，并核对编解码相关的分发要求。仅列出上游主页、文件名或版本号不必然满足这些义务。请勿将发行包中的所有组件一并宣布为 MIT 等单一许可。
- 参考盘中的本地短片与配乐由 [`tools/orbit.py`](../tools/orbit.py) 生成。网页快捷方式只打开外部网站，不包含网站视频文件。
