# 0.9.0-dev.1 · 怎么核对附件和交接源码

**本地开发预览。** 建议标签 `v0.9.0-dev.1` 不是已创建的 GitHub 标签。目标 `SFGFDSD/Aster`，旧基线 `v0.8.0` 不改动。当前不是稳定版，也未获公开再分发批准。未验证默认硬件加速配置、实听或系统级浏览器隔离。不要输入账号密码。试用从 [START.txt](START.txt) 开始。

## 只试用，需要下载哪些文件？

文件名前缀均为 `Aster-0.9.0-dev.1-`。保留外部 `SHA256SUMS`，先校验、再解压。整包摘要和字节数也列在随批的 Release 草稿。校验和只能发现内容差异，不能独立认证发送者。

| 文件后缀 | 用途 |
|---|---|
| `VirtualBox.7z` | **直接启动用这一份**。完整解压得到 `Aster/`，另复制试验机再添加 `.vbox`。不要启动唯一基准盘 |
| `Transfer.zip` | 要带入自己的项目、演练灯廊和回声笺、迁旧盘或导出时用。内含 `Transfer/`、校验程序、合成网页和清单，宿主 Python 3.11+，无需编译 |
| `Guide.pdf` | 带真实客体截图的十二页试用手册，含回声笺写入与冷启对照。图片来自本次 QEMU 操作，不是默认 VirtualBox 认证。完整说明仍以文本手册为准 |
| `Storage.html` | 只读离线报告。可切换两张真实截屏、查看记录和校验值。不是操作系统模拟器，不负责存档。要自己测试请用 Transfer 里的 `IndexedDB.html` |
| `From08.xz` | **可选的小带宽替代**，搭配 Transfer 和从旧版发行包全新解出的 0.8 空盘。`carry.py` 直接读取此文件；不要先解开它。结果与完整版 VM 的盘和配置逐字节相同。**不用于升级使用过的盘** |
| `Source.zip` | 此次交接提交的文件树，不含 `.git`。内含内核、桌面、依赖清单、许可、lwIP 源码、构建入口和测试。先读 [BUILD.md](BUILD.md) |
| `Commits.bundle` | 可选的 Git 增量，需本地已有 `v0.8.0` 所指的完整提交。保留分步审查记录，不需登录或联网 |
| `Evidence.7z` | 验收表、脱敏日志、脚本与输入摘要、合成操作的截图、故障记录和本地声卡样本。先读 `Evidence/README.md`，再读 `FINAL.md` 的解包回执。**不含用过的虚拟盘、外站声画** |
| `EvidenceText.7z` | 同一批证据的文字版，体积小。保留对应的日志、指标、校验和与结论，但不带 PNG 或 FLAC |
| `ThirdPartySources.7z` | 依赖源档、补丁、索引及校验材料，不是启动包。内容和历史签名范围见 [第三方说明](../third-party/README.md) |

需要保存附件时，先把它们下载到自己能长期保留的位置。首次使用建议另留一套未动过的附件、摘要和旧版本；上游服务器上的历史文件将来可能不再可用。

## 先核对，后登记

把要核对的文件和摘要放在同一目录。Windows 上可用 `Get-FileHash .\文件名 -Algorithm SHA256` 与相应行逐字比较。下面是 GNU/Linux 示例，所有路径仅为举例，目标目录须全新。

```sh
sha256sum -c SHA256SUMS                    # 下载了完整一批时
# 只下载了虚拟机？在同一目录另用这一行，只查它：
grep '  Aster-0\.9\.0-dev\.1-VirtualBox\.7z$' SHA256SUMS | sha256sum -c -
```

用可信的 7-Zip 分别解压 VM、Evidence 和源档，用支持 UTF-8、空目录和扩展时间戳的程序解压两个 ZIP。不要把不同版本叠在同一个目录。下面假设 `Aster`、`Transfer`、`Aster-0.9.0-dev.1`、`Evidence` 和 `Upstream` 都是同级目录。

```bash
set -euo pipefail
(cd Aster; sha256sum -c SHA256SUMS; sha256sum -c Extras.sha256)
(cd Transfer; sha256sum -c SHA256SUMS)
(cd Upstream; sha256sum -c SHA256SUMS)
cd Aster-0.9.0-dev.1
python3 tools/verify.py --profile --clean --vm ../Aster/Aster.vbox --system docs/SYSTEM.id ../Aster/Aster.vdi
cmp docs/IMAGE.sha256 ../Aster/SHA256SUMS
python3 tools/catalog.py ../Aster/Aster.vdi | cmp docs/CONTENTS.tsv -
python3 tools/provenance.py --disk ../Aster/Aster.vdi --audit ../Upstream/sources
python3 tools/depot.py signed ../Upstream/sources ../Upstream/indexes
python3 tests/evidence.py check ../Evidence
python3 tests/recheck.py ../Evidence              # 核对脚本、输入与可重读的事件数值
```

`--clean` 和 `--profile` 只对未登记、未改动的基准。旧版救援、虚拟机完整克隆、新旧 UUID 冲突都先看 [TRANSFER.md](TRANSFER.md)；不能从一个差分盘的父盘推断最新内容。没有下载源档和证据时，试用不需要它们对应的检查命令。`signed` 还需 `sqv` 和可信 Debian 密钥环。`recheck.py ../Evidence --audio` 另用 NumPy 与 python-soundfile 对照 PCM。只拿到轻量文字档 `EvidenceText.7z` 时，解压出 `EvidenceText/`，把上述两条证据命令的目录改为 `../EvidenceText`，不要加 `--audio`。它不含图片和声音，不能凭它核画面或听音。

## 维护者：取得提交，不发布

以一份**独立**的现有 0.8 仓库副本为起点，检查工作区和旧标签；不要在不清楚状态的个人工作区上操作。下面的 `git fetch` 读本地文件，不推送。检查结果应与**外部**交接单列出的完整提交一致。若已有同名分支，先换全新目录核查，不要强推、重置或强制移动标签。

```bash
set -euo pipefail
B=/path/to/Aster-0.9.0-dev.1-Commits.bundle
test -z "$(git status --porcelain)"
test "$(git rev-parse 'v0.8.0^{commit}')" = cd46c7601fb326d87732130593d1d2075f2c3ea9
git bundle verify "$B"
git bundle list-heads "$B"
git fetch --no-tags "$B" refs/heads/preview/v0.9.0-dev.1:refs/heads/preview/v0.9.0-dev.1
git switch preview/v0.9.0-dev.1
git log --reverse --oneline v0.8.0..HEAD
git rev-parse HEAD
```

没有对应基线直接阅读 Source 即可。`git archive` 的 ZIP 注释包含提交 ID，可用 `unzip -z` 查看。持有可信提交时，再与 `git archive` 导出的相同前缀和所有文件逐项比对。不要把从 ZIP 解压而来的不明脚本当作信任根。

## 维护者：制作与重新验证

1. 干净提交中按 BUILD 路线 A 建新目录。对照 `docs/SYSTEM.id`、`docs/CONTENTS.tsv`、原始逻辑盘、内核和桌面摘要。自建 VDI 的 UUID、MAC、XML 可能不同，先做逻辑验证。**不要为了通过整文件校验去改 UUID。** 本批打包工具只接受 `docs/IMAGE.sha256` 里的原始清洁文件对；更换候选必须另立版本、更新指纹并重跑测试。精确恢复本批文件可用 [重组工具](TRANSFER.md)。
2. 先冻结盘和操作脚本，记录构建点；再提交静态报告、手册和发布说明。确认代码文件和构建输入没有变化。使用独立空的输出目录，禁止递归打包 VM 工作目录。`package.py` 明列复制项目，不复制快照和调试文件。以下在含正确分支的干净源码仓库根执行，路径替换为真实绝对路径。

```bash
set -euo pipefail
test -z "$(git status --porcelain)"
test "$(git symbolic-ref --short HEAD)" = preview/v0.9.0-dev.1
O=$(mktemp -d); C=/path/to/verified-pristine-pair
BASE08=/path/to/clean08/Aster.vdi
P=Aster-0.9.0-dev.1
python3 tools/package.py vm "$C" "$O"
python3 tools/package.py transfer "$O"
python3 tools/carry.py "$BASE08" "$O/$P-From08.xz" "$C" --pack
python3 tools/carry.py "$BASE08" "$O/$P-From08.xz" "$O/reassembled"
for f in Aster.vdi Aster.vbox SYSTEM.id SHA256SUMS; do cmp "$C/$f" "$O/reassembled/$f"; done
git archive --format=zip -9 --prefix="$P/" --output="$O/$P-Source.zip" HEAD
git bundle create "$O/$P-Commits.bundle" refs/heads/preview/v0.9.0-dev.1 ^v0.8.0
# 已准备好并核对过对应源档、历史索引时：
python3 tools/package.py depot /path/to/Upstream/sources /path/to/Upstream/indexes "$O"
```

3. 从生成的附件重新解压至**另一目录**。执行上文的包内校验，核对源树，走 BUILD 路线 A。用 `qemu-img compare -f raw -F vdi "$WORK/aster.raw" ../Aster/Aster.vdi` 比较整块逻辑盘。按 [VBOX.md](VBOX.md) 先在副本上检查登记，再分别做现场硬件测试或明确标为未测。不要混用 IEM 和默认引擎。
4. `T16`：在已验过的解压版 Source 根目录，使用一个全新的短路径 `T`。以下可先用 `tests/rollback.py` 创建只含两份合成便笺的旧盘；已有该专用样本时跳过创建，不要使用个人盘。脚本检验助手文件与 IndexedDB 单页样例的一致性，在 TCG 用 PS/2 走手册和回声笺关机核对，逐次重开新进程，最后重新读旧版副本。离线测试不会启用 F8 访问网络。还要人工对照关键画面。

```bash
T=$(mktemp -d /var/tmp/ast.XXXXXXXX)
python3 tests/rollback.py "$BASE08" "$T/pair" --create
python3 tests/handbook.py ../Aster ../Transfer "$T/session" --old "$T/pair/test.vdi"
```

5. `T16` 的实际结果单独放在同批证据包及外部交接单，不在待测压缩包里预写通过。只挑选无敏感数据的合成用例日志、图像和有权提供的素材；外站用 `tests/evidence.py summary` 只留数值。不要递归归档测试输出。逐件人工审查后运行 `python3 tests/evidence.py seal /path/to/Evidence --reviewed`，用 7-Zip 打包，从另一目录完整解压再执行 `check`。核对 PDF 截图、文字、页数。可用 `python3 tools/storage_receipt.py ../Evidence NewCard.html` 从已经复核的**本批完整版**证据重建 Storage.html（只接受本次两张原 PNG 和配套清单）。最后对附件求 SHA-256。清单不含自身、Release 草稿或未打算交付的文件。

## 仍未获准的步骤

提交、标签建议和发版草稿不代表公开发布。正式发布前须补齐真实硬件验证，复查未过项、安全边界和各组件再分发权利，再由项目所有者确认目标仓库、提交、版本、附件名、大小和摘要。仅在获得明确授权、账号确有权限后执行远端操作。不要在聊天或仓库内保存访问令牌。若发布，必须从真实下载页复取核验并跑 T16；有差异先说明、保留旧版、修复后另发补丁，不静默替换同名附件。
