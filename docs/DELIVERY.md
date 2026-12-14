# Aster 0.10.1 · 下载、复编与核验

## 文件与角色

从 [v0.10.1 发行页](https://github.com/SFGFDSD/Aster/releases/tag/v0.10.1) 取同一版文件。共 8 件，附件下文略去 `Aster-0.10.1-` 前缀。GitHub 自动生成的两份源代码压缩包**不是**可启动整机。

| 附件 | 用法 |
|---|---|
| `VirtualBox.7z` | 唯一必需的开机包。含配套 `.vbox`、未启动的 `.vdi`、文档、校验和与许可。完整解压到新目录，仅登记可写副本。 |
| `Transfer.zip` | 离线工具，Python 3.11+。含 `Pair.html`、`Window.html`、`IndexedDB.html`、灯廊样例与说明。 |
| `From-0.10.0.xz` | 仅限另一份从原始 **0.10.0** 整机 7z 重新解出的空 VDI。配 Transfer 重组新空机，不能迁移资料。 |
| `Source.zip` | 本版发布提交的 Git 快照，先读 `START-HERE.md`。不含预编译系统运行库、Oracle 软件、用户盘或个人参数。 |
| [沿用 0.10.0 的第三方源档](https://github.com/SFGFDSD/Aster/releases/download/v0.10.0/Aster-0.10.0-ThirdPartySources.tar) | 非重复附件。对应的 109 组 Debian 源档、上游的 Mesa 源码、lwIP 及组件表，不含维护用历史索引。见 [第三方说明](../third-party/README.md)。 |
| `QuickStart.html` | 离线中文上手页，含实际客体画面和本机校验。 |
| `Guide.pdf` | 与上手页配套的可打印中文指引。[排版字体说明](Guide-Fonts.txt)。 |
| `SHA256SUMS` | 同批手工添加附件的字节摘要（文件名也带版本前缀），不包含这个清单自身或 GitHub 自动生成的压缩包。 |
| `Commits.bundle` | 基于 `6ecaf38` 的 Git 增量，用有祖先的克隆导入。无发行标签，不能替代机器。 |

## 校验干净盘

先核对发行附件 `SHA256SUMS`，在可信独立目录内按需比对已下载文件。不要和 VM 内层两件套的同名清单混用。摘要用于查异，**不是签名**。以下在本版源码根目录执行，`C` 指另行解压的本版完整 VM 包，首次登记前：

```bash
set -euo pipefail
C=/lab/new/Aster-0.10.1
(cd "$C"; sha256sum -c SHA256SUMS; sha256sum -c Extras.sha256)
cmp docs/IMAGE.sha256 "$C/SHA256SUMS"
cmp docs/SYSTEM.id "$C/SYSTEM.id"
cmp docs/CONTENTS.tsv "$C/CONTENTS.tsv"
python3 tools/verify.py --clean --profile --vm "$C/Aster.vbox" --system docs/SYSTEM.id "$C/Aster.vdi"
python3 tools/catalog.py "$C/Aster.vdi" | cmp docs/CONTENTS.tsv -
python3 tools/provenance.py --disk "$C/Aster.vdi"
```

登记可能改写 XML；使用过的盘不再与原始整文件哈希相等。不要发布、上传或覆盖任何已经启动过的盘。对工作机另用 [TRANSFER.md](TRANSFER.md)。

## Git 增量

前身是 `v0.10.0`。精确基点 `6ecaf38d32e7a47f2d8341d173087bee3b48eda8`。下面只在**另一个干净克隆**内读入、比较和创建新的本地分支。已有同名分支时先停；不要强制覆盖或移动原分支。

```bash
git cat-file -e '6ecaf38d32e7a47f2d8341d173087bee3b48eda8^{commit}'
git bundle verify ../Aster-0.10.1-Commits.bundle
git fetch ../Aster-0.10.1-Commits.bundle refs/heads/work/v0.10.1
git diff --stat 6ecaf38d32e7a47f2d8341d173087bee3b48eda8 FETCH_HEAD
git switch -c work/v0.10.1 FETCH_HEAD
git fsck --full
```

## 复编和重新包装

[BUILD.md](BUILD.md) 的 `from08` 只从核验过的 0.8 原始空盘重用第三方运行环境和指定资源，重编 0.10 的内核与桌面。不要拿数据迁移工具代替编译。源码组装路线另列。不同编译器的结果未必逐字节相同。即使逻辑盘完全相同，虚拟盘和机器 UUID 仍是新生成的。

以下只用于**再打包已经钉住的 0.10.1 参考盘**；工具拒绝另一份 UUID 不同的构建。不要改掉检查来冒充本次结果。要切换参考盘就另开工作目录、重新验收和记录指纹。`O` 为新建空目录。

```bash
O=$(mktemp -d /var/tmp/aster10-pack.XXXXXXXX)
python3 tools/package.py vm "$C" "$O"
python3 tools/package.py transfer "$O"
python3 tools/carry.py /lab/Aster-0.10.0/Aster.vdi "$O/Aster-0.10.1-From-0.10.0.xz" "$C" --pack
python3 tools/carry.py /lab/Aster-0.10.0/Aster.vdi "$O/Aster-0.10.1-From-0.10.0.xz" "$O/rebuilt"
cmp "$C/Aster.vdi" "$O/rebuilt/Aster.vdi"
cmp "$C/Aster.vbox" "$O/rebuilt/Aster.vbox"
# 可选，本版没有重复上传这个 TAR。用于校验内容时与 0.10.0 的 TAR 比较：
python3 tools/package.py sources /lab/Upstream/sources "$O"
```

用可信解压器把包完整展开到新目录，`python3 tests/handbook.py /lab/review/Aster-0.10.1 /lab/review/Transfer /lab/test` 复查上手和冷读。另用本版 `tests/pointer.py`、`tests/patch.py`、`pair.py`、`pair_guard.py`、`pair_changes.py`、`choosers.py`、`form.py`、`reflow.py` 和 `previous.py`。界面用例抓帧、读取停机磁盘并在新目录操作，只用指定合成盘。不要给这些测试传真实工作盘。

## 范围

[本版验收](TESTS.md) 与 [Aster Workshop](https://github.com/SFGFDSD/Aster-Workshop) 按版本与平台区分实测与复测步骤。不把旧预览、IEM 软件执行或 QEMU 录音当成 Windows 硬件虚拟化或扬声器的验收。不要把个人盘、快照、剪贴板、浏览记录、未审查的日志或第三方网页提交到仓库。开发回归仍在本工程 `tests/`；使用历史资料时核对版本和提交。
