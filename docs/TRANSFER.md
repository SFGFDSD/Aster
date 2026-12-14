# 只读迁移、收发文件与回退

**最重要的一点：工具从不把新内容写到输入盘。** 每次导入都得到一个新的工作副本。之后要启动新的 `.vbox`，继续交换也用它当前的独立 VDI，不要一直拿最初的空白盘当输入。Aster 不监听宿主目录，共享文字不传文件，没有实时共享文件夹或宿主拖放。

## 0　先备份，有以下情形先停

1. 在客体正常关机，等管理器显示「已关闭」。不是暂停或「已保存」。备份**整个 VM 目录**，包括 `.vbox`、虚拟盘、Snapshots 和其他引用介质，另留一份离线副本。记录旧机名字、UUID、版本、当前快照和文件哈希。保留可直接回退的旧机。
2. 有快照、链接克隆或多盘时，保留整条链，在 VirtualBox 里对**当前状态**做一次「完整克隆」，核对克隆的存储设置。只把克隆产生的、已关机的独立动态 VDI 1.1 交给工具。不要对基盘猜最新数据，也不要手动移动差分盘。工具不能从一个基盘检测到所有外部子快照，也不能替你判断 VM 是否在运行。
3. 不对正在写入、加密、未完成合并或来历不明的盘操作。不挂载真实块设备。所有路径用自己拥有的本地空闲目录，避免网络盘、同步目录、符号链接、重定向和他人可写目录。不要以管理员身份执行。请确认有几 GiB 的可用磁盘和内存；离线校验会读取文件内容，峰值取决于各代数据量。建议 64 位宿主至少有 4 GiB 可用内存。
4. 核实附件的 SHA-256。完整解压 `Aster-0.10.1-Transfer.zip`。工具使用 **Python 3.11 或更新版本的标准库**；在 Debian amd64 实测。Windows 命令示例未经实机验收，PowerShell 可用 `py -3` 替换 `python3`。路径包含空格时务必加引号。Linux、macOS 要使用 UTF-8 文件名环境。不要用 `python -O` 运行测试。

### 名称约定

以下在解压后的 **Transfer** 目录运行。使用完整路径，输出目录的父目录须已存在；输出目录本身**不能存在**。`clean` 指本次未启动的 0.10.1 原盘备份；`old` 指旧机**独立克隆**而非原件；`live` 只是当前工作机，做交换时它必须关机。

```sh
python3 --version
python3 tools/transfer.py --help
python3 tools/verify.py --clean --profile --vm /lab/clean/Aster.vbox --system docs/SYSTEM.id /lab/clean/Aster.vdi
```

三个不同的校验不要混用：整文件 SHA-256 查未使用的附件；`--system` 比较逻辑固定区（含内核和系统文件）与本版指纹；Prism 校验检查用户区已提交的根、条目和正文。登记、克隆、启动或保存后，容器头和 XML 会变化。用过的盘只查 `--system` 和数据，不再加 `--clean --profile`。返回值仅针对成功解析的命令；`2` 也可能是命令行参数错误，请阅读输出。

| `verify.py` 结果 | 动作 |
|---|---|
| 0，没有损坏警告 | 继续核对版本、来源、所选代。空的旧盘必须确认确实从未写过。 |
| 2 且明确写出损坏/回退 | 暂停迁移，留证据和原盘。仅在确认另一代实际内容后，才在**新副本**上显式接受恢复。 |
| 1、未知版本、两代都坏、摘要不符、未发布数据、IO 或参数错误 | 停止；不要格式化、把空白盘当恢复结果或关闭检查。优先找独立备份。 |

## 1　把作品放进收件箱

**先做一次内置样例练习。** 交换包 `sample/灯廊` 有 11 个文件、3 个目录（含空目录），逻辑字节 43,204，分配 73,728 B。ZIP 解压器可能忽略 UTC 秒、更新目录时间或不展开空目录。若要精确复现样例，先在 Transfer 目录运行 `python3 tools/check_exchange.py sample /lab/training`，在以下两处都改用 `/lab/training/灯廊`。它仅校验随包的固定样例并把副本还原到新目录，给 14 个项目设定测试时间 1709222399。**不可用这个命令给自己的文件补时间**。真实导入总是以实际文件系统中的 mtime 为准。

```sh
python3 tools/transfer.py import /lab/clean/Aster.vdi /lab/import-plan sample/灯廊 --system docs/SYSTEM.id --plan
python3 tools/transfer.py import /lab/clean/Aster.vdi /lab/demo sample/灯廊 --system docs/SYSTEM.id
python3 tools/verify.py --system docs/SYSTEM.id --vm /lab/demo/Aster-0.10.1.vbox /lab/demo/Aster-0.10.1.vdi
```

第一条只产出 `plan.json`。查看 `entries`、`estimated_allocation`（包括原有内容，按块）、`entries_left`（预留基础目录后）、源哈希与固定区。样例完整导入应有 `Inbox` 和一棵含根共 14 项的树，空目录也有记录。第二条会重新读取全部输入；两步之间不要改素材和盘。检查新目录内 `OK`、`SHA256SUMS`、`manifest.json`，只有 `OK` 且结果正确才登记新的 `Aster-0.10.1.vbox`。例如：

```powershell
# PowerShell，示例目录 D:\AsterLab 已存在；out1 尚不存在。
py -3 tools\transfer.py import "D:\AsterLab\clean\Aster.vdi" "D:\AsterLab\out1" ".\sample\灯廊" --system docs\SYSTEM.id
if ($LASTEXITCODE -ne 0 -or !(Test-Path 'D:\AsterLab\out1\OK')) { throw '停止，检查上面的错误' }
```

在新 VM：F2 → 收件箱，先看内容。用 Ctrl+X、Ctrl+V 归档，或 Ctrl 拖到另一窗口复制。导入自己的网页只需将 `sample/灯廊` 换为完整项目文件夹，可以列多个项目。**只复制 HTML 不能同时迁移宿主网站存储或账号**。原站若有“导出数据”，先导出不含秘密的文件，经收件箱传入，再使用原作的“导入”功能。

第二次收件：先关掉 `/lab/demo`，从它的最新独立盘生成下一份，保留首次编辑：

```sh
python3 tools/transfer.py import /lab/demo/Aster-0.10.1.vdi /lab/demo2 "/lab/my files/Page2" --system docs/SYSTEM.id
```

- 同名项整批拒绝，不覆盖。先在客体移出收件箱原项，或改宿主副本的名字，再选**新的输出目录**。桌面收到新文件不代表旧机也收到了。
- 名称须可移植，UTF-8 每段 ≤255 字节，含 `/home/aster/Documents/` 的完整路径 <480 字节。避免控制字符、Windows 设备名、尾点/空格、仅大小写或 Unicode 规范化不同的名字。不要导入链接、设备和极深目录。无权限、源数据变化或容量不足都应停止。
- 只存普通文件、目录、名称、整秒 mtime 和内容。时间按 UTC 存储，纳秒向下取整，1970 年前拒绝；不带 ACL、xattr、硬链接关系、创建和访问时间。时间不详的素材不要随意补造“原始时间”。工具不执行输入网页。

## 2　用发件箱带回宿主

在 F2 里选择文件或整个项目 → 右键「复制到发件箱」。核对副本和状态提示，等待完成再正常关机。以下假设最后工作的机器是 `/lab/demo` 而非 `/lab/demo2`：

```sh
python3 tools/verify.py --system docs/SYSTEM.id /lab/demo/Aster-0.10.1.vdi
python3 tools/transfer.py export /lab/demo/Aster-0.10.1.vdi /lab/sent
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

旧版交换演练例：只把 `GALLERY` 后的 `01` 改为 `41` 再发送整个项目，导出仍为 14 项、43,204 B。目录 `灯廊` 的时间和 `灯廊/index.html` 的 SHA-256、时间共两行差异；其余无差异。副本有 14 个不同的 ID，不算内容差异。若没有编辑过，出现意外差异先核对输入盘、路径、导出范围及宿主解压时是否损失时间。

### 网页应用的数据随什么走？

- **带走内容**：优先用网页自己的导出按钮，把得到的业务文件放入发件箱，再按第 2 节导出。这比把数据库目录当作品复制更适合换系统。只复制 `index.html` 或收藏不会带走数据库、文本快照或账号。第一次导入可以先试单页 [回声笺](GUIDE.md#回声笺)。
- **保留可恢复状态**：等网页写完，正常关机后留整机备份。独立应用分别使用 `.aster/IDB-编号`、`.aster/State-编号`，还依赖应用登记、原件身份和来源。不要单拷或改名 SQLite 文件；刚提交的数据可能还在 `-wal` 日志里，附件还在别的文件中。`-shm` 索引由引擎重建。不要把隐藏文件当成清理缓存的目标。
- **共享选择也跟着偏好走**：同版完整克隆、恢复备份和重建可能带回当时的「开启共享」。先在 VirtualBox 禁用共享，在隔离的副本核对开关，确认后再决定是否重新允许。不要运行来路不明的个人卷。
- **同版另建副本**：对已关机、两代正常、已核验的独立 0.10.1 盘，先 `--all` 另导一份清单和 ZIP，再从这份**盘**向同一固定区的干净 0.10.1 盘预演和重建。`Personal.zip` 含私密状态，不能分享；它不是 `rebuild` 的输入，也不能直接解压到收件箱来恢复应用。所有输出路径必须不同且不存在。

```sh
python3 tools/transfer.py export /lab/live/Clone.vdi /lab/archive --all
python3 tools/check_exchange.py verify /lab/archive
python3 tools/transfer.py rebuild /lab/live/Clone.vdi /lab/clean/Aster.vdi /lab/copy-plan --system docs/SYSTEM.id --source-system docs/SYSTEM.id --plan
# 审核计划后再执行：
python3 tools/transfer.py rebuild /lab/live/Clone.vdi /lab/clean/Aster.vdi /lab/copy --system docs/SYSTEM.id --source-system docs/SYSTEM.id
```

确认 `OK`、`manifest.json` 与计划中的文件、ID、时间和哈希，添加新目录里的 `Aster-0.10.1.vbox`，从原有应用图标检查记录。换系统指纹时这不是升级工具，**不能跨开发镜像重组**。旧版仅存在于内存的 IndexedDB 在关机后没有可导入的持久副本。已损坏、只读或提示回退时不要照搬此例，先看第 4 节。

<a id="from100"></a>

### 用过 0.10.0？把资料带到 0.10.1

**不用原地打补丁。** 如果只想试用，直接另开 0.10.1 空机即可。要保留资料，先读第 0 节。在 0.10.0 内正常关机并完整备份，再用 VirtualBox 对当前状态做**独立完整克隆**。下例的源是克隆出的单盘 `Clone.vdi`；目标是另行解压、**未启动**的 0.10.1 空盘。不能使用差分盘、快照父盘或已启动的目标机。看不准就停止。

在 **0.10.1** 的 `Transfer` 目录运行，Python 3.11+。Windows PowerShell 示例，请替换路径。`D:\AsterLab` 已存在，`check101`、`new101` 均不存在。逐条执行，失败即停：

```powershell
$old = 'D:\AsterLab\clone100\Clone.vdi'
$new = 'D:\AsterLab\Aster-0.10.1\Aster.vdi'
py -3 tools\verify.py --clean --system docs\SYSTEM.id $new
py -3 tools\transfer.py upgrade-0.10.0 $old $new 'D:\AsterLab\check101' --system docs\SYSTEM.id --plan
```

检查 `check101\plan.json` 里的目录、文件、容量。确认后再运行：

```powershell
py -3 tools\transfer.py upgrade-0.10.0 $old $new 'D:\AsterLab\new101' --system docs\SYSTEM.id
py -3 tools\verify.py --system docs\SYSTEM.id --vm 'D:\AsterLab\new101\Aster-0.10.1.vbox' 'D:\AsterLab\new101\Aster-0.10.1.vdi'
```

- 原盘固定区必须是 `9f9952c3e58b92fbc0fea00e125e1df0937be84f113f128869eb06813e9ebca3`，目标固定区必须匹配本版 `docs/SYSTEM.id`。只接受已有已校验个人代的正常源盘；不能用 `--recover` 或 `--legacy` 绕过。`.xz` 是空盘重组包，不能用于这个步骤。
- 看到 `OK`、核对 `manifest.json` 与预演条目后，只添加 **new101\Aster-0.10.1.vbox**。检查文档、应用和偏好，正常关机再开。文件字节、ID 与时间随树迁移；**旧版没有保存共享授权**。如需双向文字，在新机的 VirtualBox 与 Aster 各开启一次，见 [联动手册](FOLD.md)。不要把新的 v906 偏好反向拷入旧机。
- 两份输入不改写。需要回退时先另存试用期间的新资料，关闭新机后再开原机。不要交换硬盘、覆盖旧目录或共用 UUID。清单含文件名，和个人盘一样不要上传。

<a id="dev1"></a>

<a id="dev2"></a>

### 从用过的 0.9.0-dev.2 另建 0.10.1（可选）

**只试新机不做这一步。** 先看第 0 节。旧机在运行、保存状态、发生回退或损坏，或你分不清基盘与当前差分时都请停下。正常关机后，备份整个目录和关联介质，再从当前状态做独立完整克隆。**不要对原机操作**。源是这份克隆；目标基盘从新版 7z 另外解出，不要用已开过的新机。没有把两条工作历史合并在一起的功能。

下面在本版 Transfer 内运行，示例为 Windows PowerShell 与 Python 3.11+。把路径换成自己的路径。`D:\AsterLab` 已存在，`review`、`new10` 都不要预建。逐条检查输出；若命令失败或检查结果不符，停止，不继续下一条。

```powershell
$oldDisk = "D:\AsterLab\dev2-clone\Clone.vdi"
$clean = "D:\AsterLab\clean\Aster.vdi"
Get-FileHash -Algorithm SHA256 $oldDisk, $clean
py -3 tools\verify.py --profile --clean --system docs\SYSTEM.id --vm "D:\AsterLab\clean\Aster.vbox" $clean
py -3 tools\transfer.py upgrade-dev2 $oldDisk $clean "D:\AsterLab\review" --system docs\SYSTEM.id --plan
```

`review\plan.json` 应有 `source_system_sha256`、`system_sha256`、`source_generation`、`entries`、`estimated_allocation` 与 `entries_left`。核对路径、时间、编号、可用量和来源，含隐藏的设置和应用数据。预演不产生 VM。确认后才执行：

```powershell
py -3 tools\transfer.py upgrade-dev2 $oldDisk $clean "D:\AsterLab\new10" --system docs\SYSTEM.id
py -3 tools\verify.py --system docs\SYSTEM.id --vm "D:\AsterLab\new10\Aster-0.10.1.vbox" "D:\AsterLab\new10\Aster-0.10.1.vdi"
Get-FileHash -Algorithm SHA256 $oldDisk, $clean
```

- 两份输入的整文件 SHA-256 必须各自不变。确认输出的 `OK` 和 `manifest.json` 与预演中的 `entries`，仅添加 **new10 里的 Aster-0.10.1.vbox**，它引用新 UUID 的盘。核对旧作品、应用图标、设置和回声笺；再冷启检查一次。新盘的根代数不需要与源相同，文件、目录、对象 ID、UTC 修改时间与下一 ID 要保留。
- 只认可已发布的 dev.2 固定区 `602614ef99e867b8ebdf5ca2df0271da7175cdc2c8e68a74217fd9e648622b6b`、本版 `docs/SYSTEM.id` 和校验有效的个人树。旧盘从未写过时直接试空机，不要执行迁移。这个命令没有 `--recover` 或 `--legacy` 绕过开关。若来源为 `0.9.0-dev.1`，用它的独立克隆，把两次 `upgrade-dev2` 改成 `upgrade-dev1`，其余仍以 0.10.1 为目标。
- 若碰到未识别的指纹或数据损坏，**不要改脚本里的哈希**。先查明版本，用相应版本的恢复工具另建副本；也可从旧机导出作品，再导入新机的收件箱。不要把 `Personal.zip` 当作原样恢复数据库的方法。
- 回退：按第 4 节保留新资料，正常关闭试用机，重新启动原机。不要互换硬盘、套用旧配置、共用快照或删除旧机。旧机不会自动收到试用期间的编辑。

## 3　从 0.8 迁至 0.10.1

本次提供的 `docs/BASE08.id` 匹配 0.8 正式发行固定区，不等于整盘哈希。对照 [基线说明](BASELINE.md)。自己编译的旧盘若不匹配，先找到当时可信的 `SYSTEM.id`；不要现场对未知盘算一个摘要当作可信基准。

```sh
python3 tools/verify.py --system docs/BASE08.id /lab/old/Clone.vdi
# 有文档时额外救一份，含隐藏配置和用户数据，勿上传：
python3 tools/transfer.py export /lab/old/Clone.vdi /lab/old-backup --all
python3 tools/transfer.py migrate /lab/old/Clone.vdi /lab/clean/Aster.vdi /lab/upgrade-plan --source-system docs/BASE08.id --system docs/SYSTEM.id --plan
```

请逐项审阅 `upgrade-plan/plan.json`：来源代号、`source_payload_checked`、`recovered`、隐藏状态 `legacy_state`、相对路径、空目录、字节哈希、日期和冲突。真空白旧盘没有可导出用户代，`--all` 会停止；仅在确认本就空白时从全新盘试用。旧 v0 只有目录校验，须人工核验正文，**明确接受此限制后**才在命令末尾另加 `--legacy`。旧 v1 同时验证正文。保留原始文件；异常的旧状态可能另保存为 `Recovered-*.bin`。遇到保留名 `.aster` 或同名非目录的 Desktop、Trash、Downloads、Inbox、Outbox、Applications 等冲突时停止，先离线导出，不要在旧盘上批量改名。

```sh
python3 tools/transfer.py migrate /lab/old/Clone.vdi /lab/clean/Aster.vdi /lab/upgrade --source-system docs/BASE08.id --system docs/SYSTEM.id
python3 tools/verify.py --system docs/SYSTEM.id --vm /lab/upgrade/Aster-0.10.1.vbox /lab/upgrade/Aster-0.10.1.vdi
```

正式输出的新机和 VDI 使用新标识。工具在发布前对读回树和清单做逐项比较，复核固定区和两份输入哈希。再自行比较 `plan.json` 与 `manifest.json`，同一次迁移的 `entries` 应相同；新盘代号可重排。每次迁移都是**从旧源到全新副本**，不是把旧盘反复叠加到已用的 0.10.1 上。首次进桌面后再检查：

- F2 按路径逐件核对名字、目录和时间。隐藏文件可在 F6 → 文件与输入打开。`.aster` 是受保护的状态目录，不是作品目录。
- 在桌面按 Ctrl+B 打开星板，检查 `.Board.json` 的任务。F6 对照 `.volume`；F1 → Ctrl+Shift+O 看旧 `Bookmark.url` 是否出现一条可用收藏，不点击不可信网址。
- 正常关机重开，确认偏好、任务、收藏没有丢失或重复；再核对旧源哈希。**新格式不能挂回旧内核**。

## 4　异常时只读救援和回退

1. 停写，保留出现错误时的整份 VM，不要试图把空卷初始化。另在独立克隆上 `verify.py --system ...`，留存日志、两代结论和哈希。校验通过只说明格式与已校验数据可读，不证明最后一次写入已生效。若两代共享的块损坏，两代可能都无法恢复。
2. 一代损坏、另一代确实有效时，文件窗口标「只读保护」，打开的便笺可查找、全选和复制。点击「恢复」仅打开设置中的说明。确认要用哪一代，先试 `transfer.py export DISK NEW_DIR --all --recover`。这会生成 `Personal.zip` 和完整清单，**含历史、缓存外的个人状态和网站数据**，不要分享。旧盘接受恢复后可在上述 `migrate` 预演和正式命令末尾加 `--recover`。`verify.py --export NEW_DIR` 另可按编号救出可读正文，不用它当无损迁移。
3. 0.10.1 同版恢复：`rebuild` 要求旧、新固定区一致，仅向未启动的干净基盘副本写入选中的有效树。先预演，再换目录正式做。仅在确实有损坏且确认损失范围后才加 `--recover`。

```sh
python3 tools/transfer.py rebuild /lab/broken/Clone.vdi /lab/clean/Aster.vdi /lab/rebuild-plan --system docs/SYSTEM.id --source-system docs/SYSTEM.id --recover --plan
python3 tools/transfer.py rebuild /lab/broken/Clone.vdi /lab/clean/Aster.vdi /lab/restored --system docs/SYSTEM.id --source-system docs/SYSTEM.id --recover
```

4. 两代均坏，文件窗口显示「无法读取个人卷」时，目录内容**未知**，不是 0 项或已被清空。此工具不能修复。保留现场，换独立备份；不得将 `--recover` 理解为忽略任意损坏。失败的输出可能有 `.part` 或不完整目录，**没有 `OK` 不使用**；纯 `--plan` 本来就不生成 VM 或 `OK`。
5. 回退到 0.10.0、0.9 或 0.8：在新机把新资料复制到发件箱，正常关机，从独立克隆离线导出。保留新机目录，切回未动过的旧机/整机备份。不要将新 VDI 接到旧 VM 上；没有反向转换整卷的功能。重新登记备份前处理重复 UUID，选「仅移除登记」，不要「删除所有文件」。

## 5　小带宽重组（不是迁移）

常规开机直接用本版完整 7z。已有原版 `Aster-0.10.0-VirtualBox.7z` 且只拿了小增量的用户，可**重新解压**一份从未登记、从未开机的 `Aster-0.10.0/Aster.vdi`。它的整盘 SHA-256 必须是 `c2c24c74e22cc8052d4d55c5f4e5408751d2f024ffac367924ddc1a624f74d77`。不能拿工作盘或克隆代替。先核对本批附件的哈希。不要直接解开 `.xz`。在本版 Transfer 目录执行，`rebuilt` 不存在：

```sh
python3 tools/carry.py /lab/Aster-0.10.0/Aster.vdi /lab/Aster-0.10.1-From-0.10.0.xz /lab/rebuilt
python3 tools/verify.py --profile --clean --vm /lab/rebuilt/Aster.vbox --system docs/SYSTEM.id /lab/rebuilt/Aster.vdi
(cd /lab/rebuilt && sha256sum -c SHA256SUMS)
```

`carry.py` 只读空盘，重组新的 `.vdi`、`.vbox`、`SYSTEM.id` 与 `SHA256SUMS`，无需联网或编译。再与 **Transfer/docs/IMAGE.sha256** 独立比对；若任一检查失败，不添加这台机器。手册和校验工具用 Transfer 里的版本。成功时两份机器文件与完整版内的同名文件逐字节相同，UUID 也相同，不能同时登记两份。复制到另一目录试用。这条路径**不会迁移任何旧资料**；需要时另走第 2 节的 `upgrade-0.10.0`。
