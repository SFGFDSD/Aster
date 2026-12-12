# 依赖、许可和再打包

* `files.tsv`：盘中第三方文件 → 组件；`packages.tsv`：组件 → 二进制及对应源包版本。`NOTICES.txt.xz` 是 0.8 受核验运行库的 Debian copyright/作者与许可汇编。`xz -dc third-party/NOTICES.txt.xz` 可读；固定区 `/system/ThirdParty.txt` 另附 Unicode 许可。Aster 自身生成的配置、脚本、图标、壁纸、Orbit 和程序不是外部库。测试用 Python、QEMU、VirtualBox 和 SDK 不随客体打包。
* lwIP 2.2.1+dfsg1 的源归档和 `lwIP-COPYING.txt` 随源码提供，构建脚本校验 SHA-256；适配由 `kernel/arch` 与 `kernel/lwipopts.h` 等完成。Mesa 22.3.6 的 softpipe 构建参数和上游包 SHA-256 见 `tools/build.sh`，本参考包沿用已校验的 0.8 运行库。WebKitGTK 和 JavaScriptCore 均为 2.54.3，接口 4.1 / GTK 3。并未自行编写 HTML 引擎、H.264、AAC 或中文字体。
* `artwork/pinyin.tsv` 从 Unicode 17.0.0 Unihan.zip 的 `kMandarin` 派生，Unicode License V3，见 `Unicode-LICENSE.txt`。原压缩包 SHA-256 `f7a48b2b545acfaa77b2d607ae28747404ce02baefee16396c5d2d7a8ef34b5e`；在独立源码副本运行 `python3 tools/pinyin_table.py Unihan.zip` 可再生拼音表。候选排序和短语由本项目定义。
* 允许按相应第三方条款替换库、重新链接和为调试自有修改而逆向研究；系统没有签名锁定。换库请重建所有辅助进程、更新依赖和许可表，重新检查清洁镜像。请循各条款取得完整对应源码（含发行版补丁、构建脚本等），不要只贴索引网址。

## 对应源档与复核

**不要用下载网址代替对应源包。** 随本开发预览另备 `Aster-0.9.0-dev.1-ThirdPartySources.7z`。完整解压后的 `Upstream/sources/` 是 **369 个文件、620,527,251 B**，包含 109 套固定版本的 Debian `.dsc` 及索引所列的每个构成文件（上游代码、发行版补丁、签名等），以及独立的 `mesa_22.3.6.orig.tar.gz` 和 `Unihan.zip`。另带与本项目 Source 相同的 lwIP 源码、授权文本和组件表。不要将应用源码和发布附件推入同一 Git 历史。只试用虚拟机不必另行解压此包。

- `archive.tsv` 钉住这 369 项的源名称、版本、长度、文件名、SHA-256 和取得时的来源。不同包可以来自同一套源码。**Mesa 有两种**：软件渲染器从 22.3.6 构建，Debian 库另有自己的 `mesa` 版本。不要互相替换。
- `Upstream/indexes/` 和 `indexes.tsv`：保留这次实际使用的 trixie（2026-11-21 UTC）和 trixie-security（2026-12-12 UTC）`InRelease`、`main/source/Sources.xz`。它们是**历史档案**，不宜当实时软件更新源。以后安全索引可能过期，不能因此关闭主机的软件更新校验。请独立取得可信的历史发行版密钥环。
- 文件可直接离线查阅。若需替换动态库或重新链接，参照配套 Source 的 `docs/BUILD.md`，结合 `tools/runtime.py`、`tools/build.sh`、`packages.tsv` 和各自的 `debian/rules`。不要在个人系统以特权身份执行第三方构建脚本。未逐包独立重编，没有为所有二进制证明构建可复现。

在可信的 Source 根目录中（另需 `sqv`、`debian-archive-keyring` 才能运行 `signed`）：

```sh
python3 tools/provenance.py --disk /path/to/clean/Aster.vdi --plan /new/path/sources.tsv
python3 tools/depot.py check /path/to/Upstream/sources
python3 tools/depot.py signed /path/to/Upstream/sources /path/to/Upstream/indexes
(cd /path/to/Upstream && sha256sum -c SHA256SUMS)
```

第一条核对 `docs/CONTENTS.tsv` 的 273 个非目录文件、144 个组件与 111 个去重的源版本（另有捆绑的 lwIP），给出获取清单。`provenance.py --audit DIR` 独立检查 `.dsc` 里的 SHA-256 和长度；`depot.py check` 再比对本批锁定的**每个文件**，包括 `.dsc` 本身。`signed` 另经本机 `sqv` 核验两份 Debian InRelease 签名，对照 Sources 索引和 367 份归档的路径、大小与哈希。两个独立输入只按项目基准哈希核对，**没有声称**它们受这两份索引签名覆盖。签名链本身不是对每个上传人的单独验签。

如只剩 Source，可在允许联网时显式执行 `python3 tools/depot.py fetch NEW_DIR --download` 取锁定版本（约 621 MB，**非安装步骤**）。镜像迁移、重定向或任何校验不符时会停报缺项；不可拿新版替代，按 `packages.tsv` 的 Snapshot 索引另取同名同哈希原件，再查 `depot.py check`。该命令不恢复历史签名索引；优先保存完整的 `ThirdPartySources.7z`。

**分发检查仍有未结项。** 实物归档和校验不是法律意见。此批仅交私下开发预览；公开托管前还须复核二进制与源档、各组件许可条款、动态重链接、字库、编解码和当地专利事项、源码可用期限与托管方式，且由权利人确定 Aster 原创部分的授权。请让源码与相应二进制在同一位置可取得。此文不替作者选择新的开源许可证。
