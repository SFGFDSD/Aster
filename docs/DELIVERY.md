# Aster 0.10.0 · 维护者交接

## 文件与角色

附件下文略去 `Aster-0.10.0-` 前缀。

| 附件 | 用法 |
|---|---|
| `VirtualBox.7z` | 唯一必需的开机包。含配套 `.vbox`、未启动的 `.vdi`、文档、校验和与许可。完整解压到新目录，仅登记可写副本。 |
| `Transfer.zip` | 离线工具，Python 3.11+。含 `Pair.html`、`Window.html`、`IndexedDB.html`、灯廊样例与说明。 |
| `From-dev2.xz` | 仅限另一份从原始 **dev.2** 整机 7z 重新解出的空 VDI。配 Transfer 重组新空机，不能迁移资料。 |
| `Source.zip` | 本地工作分支的 Git 快照，先读 `START-HERE.md`。不含预编译系统运行库、Oracle 软件、用户盘或个人参数。 |
| `ThirdPartySources.7z` | 对应的 109 组 Debian 完整源档、上游的 Mesa 源码、lwIP 及组件表，另附历史索引。见 [第三方说明](../third-party/README.md)。 |
| `QuickStart.html` | 离线中文上手页，含实际客体画面和本机校验。 |
| `Evidence.7z` | 脱敏的实验记录与实帧。未附用户工作机或第三方网页源文件。 |
| `Commits.bundle` | 基于 `90aca83` 的 Git 增量，用有祖先的克隆导入。无发行标签，不能替代机器。 |

## 校验干净盘

可信独立目录里，先比对外部的 `SHA256SUMS`。摘要用于查异，**不是签名**。以下在本版源码根目录执行，`C` 指另行解压的本版完整 VM 包，首次登记前：

```bash
set -euo pipefail
C=/lab/new/Aster-0.10.0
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

前身是 `v0.9.0-dev.2` (`181a6ea…`) 及公开分支在其后的两笔说明提交。精确基点 `90aca838bc76a8b58d4ce6328d1ba153c735f991`。下面只在**另一个干净克隆**内读入、比较和创建新的本地分支。已有同名分支时先停；不要强制覆盖或移动原分支。

```bash
git cat-file -e '90aca838bc76a8b58d4ce6328d1ba153c735f991^{commit}'
git bundle verify ../Aster-0.10.0-Commits.bundle
git fetch ../Aster-0.10.0-Commits.bundle refs/heads/work/v0.10.0
git diff --stat 90aca838bc76a8b58d4ce6328d1ba153c735f991 FETCH_HEAD
git switch -c work/v0.10.0 FETCH_HEAD
git fsck --full
```

## 复编和重新包装

[BUILD.md](BUILD.md) 的 `from08` 只从核验过的 0.8 原始空盘重用第三方运行环境和指定资源，重编 0.10 的内核与桌面。不要拿数据迁移工具代替编译。源码组装路线另列。不同编译器的结果未必逐字节相同。即使逻辑盘完全相同，虚拟盘和机器 UUID 仍是新生成的。

以下只用于**再打包已经钉住的参考盘**；工具拒绝另一份 UUID 不同的构建。不要改掉检查来冒充本次结果。要切换参考盘就另开工作目录、重新验收和记录指纹。`O` 为新建空目录。

```bash
O=$(mktemp -d /var/tmp/aster10-pack.XXXXXXXX)
python3 tools/package.py vm "$C" "$O"
python3 tools/package.py transfer "$O"
python3 tools/carry.py /lab/Aster-dev2/Aster.vdi "$O/Aster-0.10.0-From-dev2.xz" "$C" --pack
python3 tools/carry.py /lab/Aster-dev2/Aster.vdi "$O/Aster-0.10.0-From-dev2.xz" "$O/rebuilt"
cmp "$C/Aster.vdi" "$O/rebuilt/Aster.vdi"
cmp "$C/Aster.vbox" "$O/rebuilt/Aster.vbox"
# 另有受信的完整对应源档时才做：
python3 tools/package.py depot /lab/Upstream/sources /lab/Upstream/indexes "$O"
```

用可信解压器把包完整展开到新目录，`python3 tests/handbook.py /lab/review/Aster-0.10.0 /lab/review/Transfer /lab/test` 复查上手和冷读。另用本版 `pair.py`、`pair_guard.py`、`pair_changes.py`、`choosers.py`、`form.py`、`reflow.py` 和 `previous.py`。所有界面测试录屏、读取关机磁盘并在新目录操作，只用指定合成盘。不要给这些测试传真实工作盘。

**没有发布指令。** 保留旧版发布入口不动。公开前另确认仓库、分支、版本、附件、SHA-256、第三方许可/对应源码和普通 Windows 主机验收结果。旧版第三方组件未更换；索引与许可文件不是完整对应源归档。此处不把旧预览当作本版验收，不将试验日志、个人磁盘或 SDK 推进仓库。
