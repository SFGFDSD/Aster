# 依赖、许可和再打包

* `files.tsv`：盘中第三方文件 → 组件；`packages.tsv`：组件 → 二进制及对应源包版本。`NOTICES.txt.xz` 是 0.8 受核验运行库的 Debian copyright/作者与许可汇编。`xz -dc third-party/NOTICES.txt.xz` 可读；固定区 `/system/ThirdParty.txt` 另附 Unicode 许可。Aster 自身生成的配置、脚本、图标、壁纸、Orbit 和程序不是外部库。测试用 Python、QEMU、VirtualBox 和 SDK 不随客体打包。
* lwIP 2.2.1+dfsg1 的源归档和 `lwIP-COPYING.txt` 随源码提供，构建脚本校验 SHA-256；适配由 `kernel/arch` 与 `kernel/lwipopts.h` 等完成。Mesa 22.3.6 的 softpipe 构建参数和上游包 SHA-256 见 `tools/build.sh`，本参考包沿用已校验的 0.8 运行库。WebKitGTK 和 JavaScriptCore 均为 2.54.3，接口 4.1 / GTK 3。并未自行编写 HTML 引擎、H.264、AAC 或中文字体。
* `artwork/pinyin.tsv` 从 Unicode 17.0.0 Unihan.zip 的 `kMandarin` 派生，Unicode License V3，见 `Unicode-LICENSE.txt`。原压缩包 SHA-256 `f7a48b2b545acfaa77b2d607ae28747404ce02baefee16396c5d2d7a8ef34b5e`；在独立源码副本运行 `python3 tools/pinyin_table.py Unihan.zip` 可再生拼音表。候选排序和短语由本项目定义。
* 允许按相应第三方条款替换库、重新链接和为调试自有修改而逆向研究；系统没有签名锁定。换库请重建所有辅助进程、更新依赖和许可表，重新检查清洁镜像。请循各条款取得完整对应源码（含发行版补丁、构建脚本等），不要只贴索引网址。

**分发检查仍有未结项。** 交付为私下开发预览，未打包所有 Debian/Mesa 对应源归档；清单和许可文本不等于已经完成公共再分发义务。公开发布前需按实际二进制补齐可用的对应源码交付、核实许可证/字库/编解码和地区专利事项，并由权利人确定 Aster 原创部分的授权。此文不替作者选择新的开源许可证。

## 离线核对与对应源包清单

在完整的 Source 源码目录中：

```sh
python3 tools/provenance.py --disk /path/to/clean/Aster.vdi --plan /new/path/sources.tsv
python3 tools/provenance.py --audit /path/to/source-depot
```

第一条比对 `docs/CONTENTS.tsv`、273 个非目录文件的归属和 144 个组件，输出 111 个去重的源版本及获取办法，另含已随包分发的 lwIP。`files.tsv` 中 Aster 表示本项目内容或生成的系统配置；复合项中的 Debian-notices 代表许可汇编。清单没有自动下载或运行外部代码。普通用户不需要建立源包库。

分发准备时在独立 Debian 构建机的空目录开启正确的、带签名验证的 deb-src 索引；逐条审核输出，用 `apt-get source --download-only 源包=清单内的确切源版本` 获取完整 `.dsc`、上游归档、Debian 补丁等，不要用“最新版”代替清单版本。普通镜像没有对应版本时，从清单指向的 Debian Snapshot 取得该版本源文件并独立核实签名与索引。Mesa、Unihan 按指定原始包名放在同目录，检查脚本中的固定 SHA-256。`--audit` 校验本地库的版本、文件、长度和 `.dsc` SHA-256 清单；缺项即非零退出。它**不验证签名或许可合规**，需另核对签名、构建依赖、授权文本与所有补丁，确认可在提供二进制的同一处提供完整对应来源。不能只给出这些命令或让下载者自行补全作为公共发布的合规方案。
