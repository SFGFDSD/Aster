# 0.11.0 夜航 · 本地候选交接

这是新机，不是增量更新。旧系统保持原状。整机只需要第一个压缩包；**源码、交换包和浏览器里的选样都不能直接开机**。没有预设在线发行链接。

| 附件前缀 `Aster-0.11.0-` | 内容 |
|---|---|
| `VirtualBox.7z` | 整个 `Aster-0.11.0/`，含配对的 `Aster.vbox`、`Aster.vdi`、说明、只读核验工具及第三方通知 |
| `Source.zip` | 源代码、内核、桌面、图标母稿、测试、工具、台账及构建说明，不含用户盘、站点副本或通道内容 |
| `Transfer.zip` | 关机后导入、导出、同版重建及静态练习文件，见 [TRANSFER](TRANSFER.md) |
| `Commits.bundle` | 针对 [开发基点](BASELINE.md) 的 Git 变更，使用者不需要此文件 |
| `QuickStart.html` | 可断网查阅的开机步骤、设置路径、截屏和实测边界；不是系统本身 |
| `SHA256SUMS` | 核对本批附件；整机包内部的清单另管未启动镜像和辅助材料 |

## 验证已收到的副本

首先对压缩包核对可信的外部 SHA-256。Windows 可用 `Get-FileHash .\Aster-0.11.0-VirtualBox.7z -Algorithm SHA256`。完整解压到空目录，先核对，后注册**工作副本**。不要双击 `.vdi`，不要与旧机放在一起，也不要同时注册同一原始镜像的多份文件副本。

在解压的可信 Source 根目录执行（Bash / Python 3.11+）：

```bash
set -euo pipefail
C=/lab/unpacked/Aster-0.11.0
T=/lab/unpacked/Transfer
(cd "$C" && sha256sum -c SHA256SUMS && sha256sum -c Extras.sha256)
(cd "$T" && sha256sum -c SHA256SUMS)
cmp docs/SYSTEM.id "$C/SYSTEM.id"
cmp docs/IMAGE.sha256 "$C/SHA256SUMS"
python3 tools/verify.py --clean --profile --vm "$C/Aster.vbox" --system docs/SYSTEM.id "$C/Aster.vdi"
python3 tools/catalog.py "$C/Aster.vdi" | cmp docs/CONTENTS.tsv -
python3 tools/provenance.py --disk "$C/Aster.vdi"
```

初始 `.vbox/.vdi` 的哈希在登记、开机或改设置后改变是正常现象。已使用的盘按 [交换手册](TRANSFER.md) 核验和备份，不再套用 `--clean`。校验和用于查错，不能替代签名、来源认证或法律审查。VM 默认虚拟网卡为 NAT 且网线接通；试用建议先在副本上断开，剪贴板默认禁用。

## 开发者交接

在已有确切基点的**本地开发副本**中读取 bundle，不需要访问远程仓库：

```bash
git cat-file -e b62110d3a7a7a51294e644d487a93ba493d38d8a^{commit}
git bundle verify ../Aster-0.11.0-Commits.bundle
git fetch ../Aster-0.11.0-Commits.bundle refs/heads/work/v0.11.0
git log --oneline b62110d3a7a7a51294e644d487a93ba493d38d8a..FETCH_HEAD
git worktree add --detach ../inspect-011 FETCH_HEAD
```

没有基点可直接用 Source。构建步骤见 [BUILD](BUILD.md)；[第三方说明](../third-party/README.md) 单列沿用的运行库和对应上游源档，不把新版本自有代码、台账和说明误算成旧版整包的字节。无旧偏好迁移器、差分升级包或自动发布器。

## 再打包与测试

只在可信开发环境、独立输出目录操作。`tools/package.py vm` 只接受原始两件的精确哈希，不会打包运行过的目录、快照、测试站或日志。自行构建的不同 UUID 镜像应使用自己的指纹、标识及相应台账，不得标称本批原件。

```bash
O="$(mktemp -d /var/tmp/aster-release.XXXXXXXX)"
python3 tools/package.py transfer "$O"
python3 tools/package.py vm "$C" "$O"
# 另在本地 Git 工作树、对应提交上执行：
git archive --format=zip --prefix=Aster-0.11.0-Source/ -o "$O/Aster-0.11.0-Source.zip" HEAD
git -c pack.threads=1 -c pack.compression=6 -c pack.window=0 bundle create "$O/Aster-0.11.0-Commits.bundle" refs/heads/work/v0.11.0 ^b62110d3a7a7a51294e644d487a93ba493d38d8a
```

将新包按开头的步骤重新解开并核对，在[专用试验环境](TESTS.md)用 `python3 tests/handbook.py "$C" "$T" /lab/unused-name --ram 1350 --pace 1.07` 走默认便笺、灯廊、同版交换与回声笺。需要多份临时磁盘空间；启动副本不得用于分发。
