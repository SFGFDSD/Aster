# 依赖、许可和再打包

* `files.tsv`：盘中系统文件（含自有文件）→ 组件；`packages.tsv`：组件 → 二进制及对应源包版本。`NOTICES.txt.xz` 是 0.8 受核验运行库的 Debian copyright/作者与许可汇编。`xz -dc third-party/NOTICES.txt.xz` 可读。固定区 `/system/ThirdParty.txt` 为该解压内容后接 `third-party/IN-IMAGE.txt`，不是只取基础汇编。Aster 自身生成的配置、脚本、图标、壁纸、Orbit 和程序不是外部库。测试用 Python、QEMU、VirtualBox 和 SDK 不随客体打包。
* lwIP 2.2.1+dfsg1 的源归档和 `lwIP-COPYING.txt` 随源码提供，构建脚本校验 SHA-256；适配由 `kernel/arch` 与 `kernel/lwipopts.h` 等完成。Mesa 22.3.6 的 softpipe 构建参数和上游包 SHA-256 见 `tools/build.sh`，本参考包沿用已校验的 0.8 运行库。WebKitGTK 和 JavaScriptCore 均为 2.54.3，接口 4.1 / GTK 3。并未自行编写 HTML 引擎、H.264、AAC 或中文字体。
* 允许按相应第三方条款替换库、重新链接和为调试自有修改而逆向研究；系统没有签名锁定。换库请重建所有辅助进程、更新依赖和许可表，重新检查清洁镜像。请循各条款取得完整对应源码（含发行版补丁、构建脚本等），不要只贴索引网址。

## 0.12.0-dev.1 嵌入项

以下四项以 `embedded.tsv` 单列，不属于后文 Debian/Mesa 对应源档。新增通知见 `IN-IMAGE.txt`，已拼入整机 `ThirdParty.txt`。SHA-256 与原始输入见源码 `tools/embedded.py`、`tools/content_rules.py` 和 `docs/CONTENTS.tsv`。这里不代表公开发行权利审查已完成。

- **使用小米 MiSans 中文版 4.009 字体**，Medium 与 Semibold 原件，仅嵌入软件。Copyright © 2020-2025 Beijing Xiaomi Mobile Software Co.,Ltd. All Rights Reserved. [官方说明与下载](https://hyperos.mi.com/font/download)；协议原件 `/system/fonts/MiSans-License.pdf`，客体 F6 → 恢复与关于标明。保留版权和协议，不单发、出售、转许可或二次改造字库。不要从磁盘取出另行打包。
- **Dark Reader 4.9.135**：[npm 发布包](https://registry.npmjs.org/darkreader/-/darkreader-4.9.135.tgz)，原始 API bundle；MIT 通知随软件，亦见 `/system/browse/DarkReader-LICENSE.txt`。
- **AdGuard Base Optimized 2.5.11.60 与 Chinese 2.1.71.36**：包括 EasyList、EasyList China。两份独立规则数据按 GPLv3 处理，见源码的 `third-party/filter-source/` 及盘内 `/system/browse/source/`（含转换脚本、两份原表、COPYING 与说明）。使用 WebKit 过滤 API，自写限定子集转换器；没有打包 AdGuard 程序、转换器或浏览器扩展。

## 对应源档与复核

0.12.0-dev.1 沿用 0.10.0 的 Debian/Mesa 运行库和对应源档；本段不包括前述新增嵌入材料。以下原包与包内说明保留原发行名，配合本版工程可复核本次使用的组件。

**[Aster-0.10.0-ThirdPartySources.tar](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-ThirdPartySources.tar)** · 613,836,800 B · SHA-256 `131f495acb05557c9c37befeed31ef5633d4db0eac3f50f5048dd0291687d86e`。这是历史依赖包名，不是本批整机。请连同本版还原后的完整开发源码、构建脚本和嵌入项说明保存。

`Upstream/sources/` 内是 **368 个文件、612,008,734 B**，包含 109 组固定版本的 Debian `.dsc` 及索引所列各组成文件（上游代码、发行版补丁、签名等），以及独立的 `mesa_22.3.6.orig.tar.gz`。根目录另带同版 lwIP 源码、授权文本、通知和组件表。保留每份源档里的许可与版权。`archive.tsv` 对照源名称、版本、长度、文件名、SHA-256 和取得时的来源。不同二进制包可以来自同一套源码。**Mesa 有两种**：软件渲染器从 22.3.6 构建，Debian 库另有自己的 `mesa` 版本。

在可信、完整的同版源码根目录，另解压 TAR 到新目录，替换以下示例路径。请勿在个人系统中以特权身份运行外来构建脚本。

```sh
(cd /lab/Upstream && sha256sum -c SHA256SUMS)
python3 tools/provenance.py --disk /lab/clean/Aster.vdi --plan /lab/new/sources.tsv
python3 tools/provenance.py --audit /lab/Upstream/sources
python3 tools/depot.py check /lab/Upstream/sources
# 可选：重新打包。输出目录应已存在、文件不能存在。
python3 tools/package.py sources /lab/Upstream/sources /lab/new
```

- `provenance.py` 对照 `docs/CONTENTS.tsv` 的 301 个文件（含自有文件）、147 个组件（143 个运行库组件和 4 个嵌入项）与 110 个去重的 Debian/Mesa 源版本。`--audit` 独立检查 `.dsc` 里的 SHA-256 和长度；`depot.py check` 再对照**每个文件**，包括 `.dsc` 本身。上面的 `sources` 模式只收锁定条目，写后再次逐份读回。历史核验针对 0.10.0。本版沿用该批 Debian/Mesa 源档，但会写入不同的说明和文件映射，重新生成的整个 TAR 字节不应与旧包相同。本轮只对照了源档清单和旧版发行元数据，未重新下载整份 TAR 或重做签名验证。压缩包中不含工作盘、构建机或签名私钥。
- `indexes.tsv` 仅记录核对时使用的 trixie 与 trixie-security 两套历史 `InRelease`、`main/source/Sources.xz` 摘要。0.10.0 的 `sqv` 签名链覆盖 367 件 Debian 组成文件，并非单独认证每个上传人。独立的 softpipe 归档按工程 SHA-256 核对；lwIP 由构建脚本另查。TAR **不含**这四份历史索引；若另持有相同历史索引、可信 Debian 密钥环及 `sqv`，可加做 `python3 tools/depot.py signed /lab/Upstream/sources /lab/Upstream/indexes`。`package.py depot` 是维护用的含索引 `.7z`，不是发布的 TAR。历史档案不能当作实时更新源。
- 如只有工程，允许联网时可显式执行 `python3 tools/depot.py fetch NEW_DIR --download` 取锁定版本，约 612 MB。镜像迁移、重定向或校验不符时会停报缺项。按 `packages.tsv` 的 Snapshot 索引找同名同哈希原件，不要改用新版冒充原件。下载地址与索引都不能替代完整对应源包。

## 许可、替换与再分发

基础运行库通知在整机 `ThirdParty.txt` 和工程 `NOTICES.txt.xz`，含 143 个组件的分组版权通知、26 份通用许可文本及 lwIP 说明。对应源档中的每个组件及其不同文件保留各自条款；这里的简述不替代全文。若需替换动态库或重新链接，参见本版工程 `docs/BUILD.md`、`tools/runtime.py`、`tools/build.sh`、`packages.tsv` 和各自的 `debian/rules`。0.8 复用路线不是对每个二进制包独立复编的证明。

- `libfaad2` 是 GPL 组件，随附 FAAD2 对应源及 Debian 包含的条款。**Code from FAAD2 is copyright (c) Nero AG, www.nero.com**。不要把动态装载理解为对第三方许可义务的豁免。
- `libopenh264-8` 来自 Debian，不是另行下载的 Cisco 专用二进制。本项目不声称由此获得 AVC/H.264、AAC 或其他专利授权。
- 字体包含 MiSans 中文版、DejaVu 与文泉驿正黑。注意各自的名称、修改、再分发要求及字体嵌入例外。网页示例中的作品和系统自带短片不要与第三方网站内容混淆。
- 这不是给整套工程另加一张统一的开源许可证。公开源码不自动授予对原创部分的任意再许可权，也不取消各组件已有的权利。若再分发，请使对应源码、构建脚本、声明和条款与二进制一同可得，保留所需期限；按所在地和具体用途复核组合分发及编解码专利要求。库存及哈希核对不构成法律意见。
