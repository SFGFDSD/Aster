# 0.12.0-dev.1 离线文件交换、同版救援与回退

> **整机停交。** [独立窗口切屏会闪黑](DISPLAY.md)。以下仅为隔离开发的操作说明；本批不提供整机或交换套件，不要动用旧机、原盘或已保全的故障副本。[交付范围](DELIVERY.md)

**这是独立新装版。** 本工具只有 `import`、`export`、`rebuild`。不能搬运旧机配置、用户卷或浏览器资料到本版。`/system/Release` 是版本标记，不是认证；示例用 `--system` 固定系统区。`rebuild` 只接受系统区逐字节相同的本版盘。

**最重要的一点：工具从不把新内容写到输入盘。** 每次导入都得到一个新的工作副本。之后要启动新的 `.vbox`，继续交换也用它当前的独立 VDI，不要一直拿最初的空白盘当输入。Aster 不监听宿主目录，共享文字不传文件，没有实时共享文件夹或宿主拖放。

## 0　先备份，有以下情形先停

1. 在客体正常关机，等管理器显示「已关闭」。不是暂停或「已保存」。备份**整个 VM 目录**，包括 `.vbox`、虚拟盘、Snapshots 和其他引用介质，另留一份离线副本。记录旧机名字、UUID、版本、当前快照和文件哈希。保留可直接回退的旧机。
2. 有快照、链接克隆或多盘时，保留整条链，在 VirtualBox 里对**当前状态**做一次「完整克隆」，核对克隆的存储设置。只把克隆产生的、已关机的独立动态 VDI 1.1 交给工具。不要对基盘猜最新数据，也不要手动移动差分盘。工具不能从一个基盘检测到所有外部子快照，也不能替你判断 VM 是否在运行。
3. 不对正在写入、加密、未完成合并或来历不明的盘操作。不挂载真实块设备。所有路径用自己拥有的本地空闲目录，避免网络盘、同步目录、符号链接、重定向和他人可写目录。不要以管理员身份执行。请确认有几 GiB 的可用磁盘和内存；离线校验会读取文件内容，峰值取决于各代数据量。建议 64 位宿主至少有 4 GiB 可用内存。
4. 下列操作假定另有同版、已核验的开发用 `Transfer` 目录（本次留档**没有**这一附件）。工具使用 **Python 3.11 或更新版本的标准库**；在 Debian amd64 实测。Windows 命令示例未经实机验收，PowerShell 可用 `py -3` 替换 `python3`。路径包含空格时务必加引号。Linux、macOS 要使用 UTF-8 文件名环境。不要用 `python -O` 运行测试。

### 名称约定

以下在解压后的 **Transfer** 目录运行。使用完整路径，输出目录的父目录须已存在；输出目录本身**不能存在**。`clean` 指本次未启动的 0.12.0-dev.1 原盘备份；`live` 只是当前工作机，做交换时它必须关机。

```sh
python3 --version
python3 tools/transfer.py --help
python3 tools/verify.py --clean --profile --vm /lab/clean/Aster.vbox --system docs/SYSTEM.id /lab/clean/Aster.vdi
```

三个不同的校验不要混用：整文件 SHA-256 查未使用的附件；`--system` 比较逻辑固定区（含内核和系统文件）与本版指纹；Prism 校验检查用户区已提交的根、条目和正文。登记、克隆、启动或保存后，容器头和 XML 会变化。用过的盘只查 `--system` 和数据，不再加 `--clean --profile`。返回值仅针对成功解析的命令；`2` 也可能是命令行参数错误，请阅读输出。

| `verify.py` 结果 | 动作 |
|---|---|
| 0，没有损坏警告 | 继续核对版本、来源、所选代。空盘必须确认确实从未写过。 |
| 2 且明确写出损坏/回退 | 停止写入，留证据和原盘。仅在确认另一代实际内容后，才在**新副本**上显式接受恢复。 |
| 1、未知版本、两代都坏、摘要不符、未发布数据、IO 或参数错误 | 停止；不要格式化、把空白盘当恢复结果或关闭检查。优先找独立备份。 |

## 1　把作品放进收件箱

**先做一次内置样例练习。** 交换包 `sample/灯廊` 有 11 个文件、3 个目录（含空目录），逻辑字节 43,204，分配 73,728 B。ZIP 解压器可能忽略 UTC 秒、更新目录时间或不展开空目录。若要精确复现样例，先在 Transfer 目录运行 `python3 tools/check_exchange.py sample /lab/training`，在以下两处都改用 `/lab/training/灯廊`。它仅校验随包的固定样例并把副本还原到新目录，给 14 个项目设定测试时间 1709222399。**不可用这个命令给自己的文件补时间**。真实导入总是以实际文件系统中的 mtime 为准。

```sh
python3 tools/transfer.py import /lab/clean/Aster.vdi /lab/import-plan sample/灯廊 --system docs/SYSTEM.id --plan
python3 tools/transfer.py import /lab/clean/Aster.vdi /lab/demo sample/灯廊 --system docs/SYSTEM.id
python3 tools/verify.py --system docs/SYSTEM.id --vm /lab/demo/Aster-0.12.0-dev.1.vbox /lab/demo/Aster-0.12.0-dev.1.vdi
```

第一条只产出 `plan.json`。查看 `entries`、`estimated_allocation`（包括原有内容，按块）、`entries_left`（预留基础目录后）、源哈希与固定区。样例完整导入应有 `Inbox` 和一棵含根共 14 项的树，空目录也有记录。第二条会重新读取全部输入；两步之间不要改素材和盘。检查新目录内 `OK`、`SHA256SUMS`、`manifest.json`，只有 `OK` 且结果正确才登记新的 `Aster-0.12.0-dev.1.vbox`。例如：

```powershell
# PowerShell，示例目录 D:\AsterLab 已存在；out1 尚不存在。
py -3 tools\transfer.py import "D:\AsterLab\clean\Aster.vdi" "D:\AsterLab\out1" ".\sample\灯廊" --system docs\SYSTEM.id
if ($LASTEXITCODE -ne 0 -or !(Test-Path 'D:\AsterLab\out1\OK')) { throw '停止，检查上面的错误' }
```

在新 VM：F2 → 收件箱，先看内容。用 Ctrl+X、Ctrl+V 归档，或 Ctrl 拖到另一窗口复制。导入自己的网页只需将 `sample/灯廊` 换为完整项目文件夹，可以列多个项目。**只复制 HTML 不能同时迁移宿主网站存储或账号**。原站若有“导出数据”，先导出不含秘密的文件，经收件箱传入，再使用原作的“导入”功能。

第二次收件：先关掉 `/lab/demo`，从它的最新独立盘生成下一份，保留首次编辑：

```sh
python3 tools/transfer.py import /lab/demo/Aster-0.12.0-dev.1.vdi /lab/demo2 "/lab/my files/Page2" --system docs/SYSTEM.id
```

- 同名项整批拒绝，不覆盖。先在客体移出收件箱原项，或改宿主副本的名字，再选**新的输出目录**。桌面收到新文件不代表旧机也收到了。
- 名称须可移植，UTF-8 每段 ≤255 字节，含 `/home/aster/Documents/` 的完整路径 <480 字节。避免控制字符、Windows 设备名、尾点/空格、仅大小写或 Unicode 规范化不同的名字。不要导入链接、设备和极深目录。无权限、源数据变化或容量不足都应停止。
- 只存普通文件、目录、名称、整秒 mtime 和内容。时间按 UTC 存储，纳秒向下取整，1970 年前拒绝；不带 ACL、xattr、硬链接关系、创建和访问时间。时间不详的素材不要随意补造“原始时间”。工具不执行输入网页。

## 2　用发件箱带回宿主

在 F2 里选择文件或整个项目 → 右键「复制到发件箱」。核对副本和状态提示，等待完成再正常关机。以下假设最后工作的机器是 `/lab/demo` 而非 `/lab/demo2`：

```sh
python3 tools/verify.py --system docs/SYSTEM.id /lab/demo/Aster-0.12.0-dev.1.vdi
python3 tools/transfer.py export /lab/demo/Aster-0.12.0-dev.1.vdi /lab/sent --system docs/SYSTEM.id
(cd /lab/sent && sha256sum -c SHA256SUMS)
python3 -m zipfile -t /lab/sent/Outbox.zip
```

未加 `--all` 只导发件箱的内容，空箱报错。输出是新的 `Outbox.zip`，不把客体文件名直接当宿主写路径。先审查 `manifest.json` 的 `member`、类型、字节、SHA-256、`mtime_utc` 和对象 ID，检查 ZIP 再手动解压到隔离的新目录。每个成员的 UTC 秒优先用 `0x5455` 时间扩展；不在可表达范围时以清单为准。只读 DOS 时间的软件会按当地时间和两秒粒度解释，解压器也可能不还原目录时间。**保留 ZIP 和清单**。不要在宿主自动执行来历不明的脚本、快捷方式、宏或网页。

### 看差异，不用执行或解压返回的文件

```sh
python3 tools/check_exchange.py verify /lab/sent
python3 tools/check_exchange.py verify /lab/sent --compare /lab/demo/manifest.json
```

第一条查 `OK`、外层哈希、ZIP 中央目录、命名、类型、内容、CRC、UTC 和清单（也支持 `--all` 生成的目录）。第二条**额外**把此次回传和第一次导入清单中 `Inbox/` 下的全部项目比较；适用于一次只导入一组演练作品，发回同名目录的情形。未发送的项目会列为缺少。只读，不向宿主展开客体路径。返回 0 表示所选检查一致；1 或参数错误应先停下；**3 表示导出自校验通过，但内容或时间有差异，请逐条审阅**。校验不验证发布人身份，也不表示 HTML 可以安全运行。

交换演练例：只把 `GALLERY` 后的 `01` 改为 `41` 再发送整个项目，导出仍为 14 项、43,204 B。目录 `灯廊` 的时间和 `灯廊/index.html` 的 SHA-256、时间共两行差异；其余无差异。副本有 14 个不同的 ID，不算内容差异。若没有编辑过，出现意外差异先核对输入盘、路径、导出范围及宿主解压时是否损失时间。

### 网页应用的数据随什么走？

- **带走内容**：优先用网页自己的导出按钮，把得到的业务文件放入发件箱，再按第 2 节导出。这比把数据库目录当作品复制更适合换系统。只复制 `index.html` 或收藏不会带走数据库、文本快照或账号。第一次导入可以先试单页 [回声笺](GUIDE.md#回声笺)。
- **保留可恢复状态**：等网页写完，正常关机后留整机备份。独立应用分别使用 `.aster/IDB-编号`、`.aster/State-编号`，还依赖应用登记、原件身份和来源。不要单拷或改名 SQLite 文件；刚提交的数据可能还在 `-wal` 日志里，附件还在别的文件中。`-shm` 索引由引擎重建。不要把隐藏文件当成清理缓存的目标。
- **普通窗口资料**：普通 HTTP(S) 页面默认用 `.aster/Profile/`。会话键和会话 Cookie 不保证跨关机；清理及防回收说明见[网站资料](SITES.md)。整机副本可能包含持久 Cookie，可恢复个人登录状态。不要上传。
- **共享选择也跟着偏好走**：同版完整克隆、恢复备份和重建可能带回当时的「开启共享」。先在 VirtualBox 禁用共享，在隔离的副本核对开关，确认后再决定是否重新允许。不要运行来路不明的个人卷。
- **同版另建副本**：对已关机、两代正常、已核验的独立 0.12.0-dev.1 盘，先 `--all` 另导一份清单和 ZIP，再从这份**盘**向同一固定区的干净 0.12.0-dev.1 盘预演和重建。`Personal.zip` 含私密状态，不能分享；它不是 `rebuild` 的输入，也不能直接解压到收件箱来恢复应用。所有输出路径必须不同且不存在。

```sh
python3 tools/transfer.py export /lab/live/Clone.vdi /lab/archive --all --system docs/SYSTEM.id
python3 tools/check_exchange.py verify /lab/archive
python3 tools/transfer.py rebuild /lab/live/Clone.vdi /lab/clean/Aster.vdi /lab/copy-plan --system docs/SYSTEM.id --source-system docs/SYSTEM.id --plan
# 审核计划后再执行：
python3 tools/transfer.py rebuild /lab/live/Clone.vdi /lab/clean/Aster.vdi /lab/copy --system docs/SYSTEM.id --source-system docs/SYSTEM.id
```

确认 `OK`、`manifest.json` 与计划中的文件、ID、时间和哈希，添加新目录里的 `Aster-0.12.0-dev.1.vbox`，从原有应用图标检查记录。换系统指纹时这不是升级工具，**不能跨开发镜像重组**。普通网页存储和独立应用是不同的资料区，不要互相覆盖。已损坏、只读或提示回退时不要照搬此例，先看第 3 节。

## 3　异常时只读救援和回退

1. 停写，保留出现错误时的整份 VM，不要试图把空卷初始化。另在独立克隆上 `verify.py --system ...`，留存日志、两代结论和哈希。校验通过只说明格式与已校验数据可读，不证明最后一次写入已生效。若两代共享的块损坏，两代可能都无法恢复。
2. 一代损坏、另一代确实有效时，文件窗口标「只读保护」，打开的便笺可查找、全选和复制。点击「恢复」仅打开设置中的说明。确认要用哪一代，先试 `transfer.py export DISK NEW_DIR --all --recover`。这会生成 `Personal.zip` 和完整清单，**含历史、缓存、Cookie、应用快照及其他可能敏感的资料**，不要分享。`verify.py --export NEW_DIR` 另可按编号救出可读正文，不能由此完整恢复整机。
3. 0.12.0-dev.1 同版恢复：`rebuild` 要求旧、新固定区一致，仅向未启动的干净基盘副本写入选中的有效树。先预演，再换目录正式做。仅在确实有损坏且确认损失范围后才加 `--recover`。

```sh
python3 tools/transfer.py rebuild /lab/broken/Clone.vdi /lab/clean/Aster.vdi /lab/rebuild-plan --system docs/SYSTEM.id --source-system docs/SYSTEM.id --recover --plan
python3 tools/transfer.py rebuild /lab/broken/Clone.vdi /lab/clean/Aster.vdi /lab/restored --system docs/SYSTEM.id --source-system docs/SYSTEM.id --recover
```

4. 两代均坏，文件窗口显示「无法读取个人卷」时，目录内容**未知**，不是 0 项或已被清空。此工具不能修复。保留现场，换独立备份；不得将 `--recover` 理解为忽略任意损坏。失败的输出可能有 `.part` 或不完整目录，**没有 `OK` 不使用**；纯 `--plan` 本来就不生成 VM 或 `OK`。
5. 回退到 0.11.0 或更早版本：在新机把新资料复制到发件箱，正常关机，从独立克隆离线导出。保留新机目录，切回未动过的旧机/整机备份。不要将新 VDI 接到旧 VM 上；没有反向转换整卷的功能。重新登记备份前处理重复 UUID，选「仅移除登记」，不要「删除所有文件」。
