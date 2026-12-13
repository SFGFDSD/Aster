# Aster 0.9.0-dev.2 · 交接与核验

## 只想试用

只拿 **`Aster-0.9.0-dev.2-VirtualBox.7z`** 即可。解压进新目录，在 VirtualBox「添加」里选 **`Aster-dev2/Aster.vbox`**。不用下载源码或执行命令。机器名带 `0.9.0-dev.2`，与之前的版本区分。不要在旧机器里换盘，旧资料不会自动出现在空机中。参见 [第一次开机](START.txt)。

| 另外的文件 | 用在什么地方 |
|---|---|
| `Source.zip` | 自研内核、桌面、工具、文档、测试与组件表。不是整机，也不是现成 Git 仓库 |
| `Commits.bundle` | 仅供已有 dev.1 祖先的 Git 仓库核对和接续。包含删除旧文件的历史，不用把 ZIP 覆盖到旧目录 |
| `Transfer.zip` | 可选的离线交换和迁移；先阅读 [TRANSFER.md](TRANSFER.md)。`upgrade-dev1` 只接受两批参考指纹，迁移到新机器 |
| `Storage.html` | 本次回声笺的两张离线实测截图，供本地核对。不是虚拟机 |
| `Evidence.7z` | 精选合成测试的启动参数、键鼠日志、串口记录、测量值与部分截图。不包含 VDI、外站原件、账号或媒体流 |

以上略去 `Aster-0.9.0-dev.2-` 前缀。源码包不含已经编译好的运行库。完整对应源档超过 600 MB，不在 7z 开机包或源码 ZIP 内；共享空间有限时，不能以依赖清单代替源档交付。可在隔离环境自行生成 `ThirdPartySources.7z` 和小带宽备用的 `From08.xz`。只以本批外部校验单标注的实际附件为准，不依赖临时构建目录。

## 维护者：校验附件

仅使用可信目录，校验和用于查异，不是签名。对压缩包核对外部 SHA-256，成功后解压到空目录。例：在解压出的 `Aster-dev2` 内，**登记前**运行：

```sh
sha256sum -c SHA256SUMS
sha256sum -c Extras.sha256
python3 tools/verify.py --clean --profile --vm Aster.vbox --system SYSTEM.id Aster.vdi
python3 tools/catalog.py Aster.vdi | cmp CONTENTS.tsv -
```

`verify.py` 检查系统和数据区、动态 VDI 引用以及默认配置。不代表 VirtualBox 在特定主机必然可用。登记、使用或克隆后不要再对工作机应用空盘要求。对比 [VBOX.md](VBOX.md)。

从解压的可信源码根目录复查（示例假定相关目录是同级）：

```sh
cmp docs/IMAGE.sha256 ../Aster-dev2/SHA256SUMS
cmp docs/CONTENTS.tsv ../Aster-dev2/CONTENTS.tsv
(cd ../Transfer && sha256sum -c SHA256SUMS)
python3 tests/evidence.py check ../Evidence
python3 tests/recheck.py ../Evidence
python3 tools/storage_receipt.py ../Evidence ../new-card.html
```

`recheck.py` 检查本次精简证据。不得用 dev.1 的证据代替；旧版核验工具留在对应标签中。认真看截屏，尤其是菜单归属、选中范围、输入框与真正的数据库读回区。不能从校验通过推导新主机上的运行结果。

## 开发分支，不改主线

这批基于 `v0.9.0-dev.1`（`619f62f8fc1b121fcd4abb5a7bde6bc6f1ddd05c`）继续开发。建议名称 `preview/v0.9.0-dev.2`。不以压缩包覆盖 main，不覆盖旧标签、旧机器或 GitHub Release。本文不执行推送、建标签、合并或发布。

若已有包含上述祖先的可信本地仓库，在**另一个干净克隆**里核验增量。以下只创建本地分支；如果已有同名分支就停止。`bundle` 不是普通源码压缩包，不能在无 `.git` 的解压目录直接使用。

```sh
git cat-file -t 619f62f8fc1b121fcd4abb5a7bde6bc6f1ddd05c
git bundle verify ../Aster-0.9.0-dev.2-Commits.bundle
git fetch ../Aster-0.9.0-dev.2-Commits.bundle refs/heads/preview/v0.9.0-dev.2
git merge-base --is-ancestor 619f62f8fc1b121fcd4abb5a7bde6bc6f1ddd05c FETCH_HEAD
git switch -c preview/v0.9.0-dev.2 FETCH_HEAD
git rev-parse HEAD HEAD^{tree}
```

核对交接单列出的提交和树。机器归档、生成文件、测试证据、缓存、私有页面和使用过的 VDI 不提交。新增开发提交请先确认自己的作者身份与许可。

## 重建和打包

构建见 [BUILD.md](BUILD.md)。以下 `C` 指从本次**原版** 7z 刚解出的目录，`O` 是另一个没有这些文件的输出目录。自建盘 UUID 不同，不能直接通过针对原始二进制的封包检查。

```sh
C=/lab/fresh/Aster-dev2
O=/lab/packages
python3 tools/package.py vm "$C" "$O"
python3 tools/package.py transfer "$O"
# 可选，BASE08 必须是官方 0.8 的未改动 VDI：
python3 tools/carry.py "$BASE08" "$O/Aster-0.9.0-dev.2-From08.xz" "$C" --pack
python3 tools/carry.py "$BASE08" "$O/Aster-0.9.0-dev.2-From08.xz" /lab/reassembled
for f in Aster.vdi Aster.vbox SYSTEM.id SHA256SUMS; do cmp "$C/$f" "/lab/reassembled/$f"; done
# 已单独取得可信的源包与历史签名索引时：
python3 tools/package.py depot /lab/Upstream/sources /lab/Upstream/indexes "$O"
```

只在另一个目录解出整机和交换包后做整包复测：`python3 tests/handbook.py ../Aster-dev2 ../Transfer /lab/new-trial`。由脚本制作的实验盘才能加进后续实验。T16 结果放在外部交接单，不用待测归档自证通过。

## 发布仍需确认

本地试用不等于硬件验收、法律审查或公开发布授权。发布者仍需复核二进制及对应源码交付、组件许可、字库、编解码器与专利、权利人授权和托管安排。默认硬件虚拟化、扬声器、媒体连续性和隔离仍有未结项，见 [兼容边界](COMPAT.md) 和 [第三方说明](../third-party/README.md)。
