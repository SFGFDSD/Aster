# 0.12.0-dev.1 · 验证入口

**整机停交。** 本轮只交离线实机对照和开发资料。新用例和输入要求见 [DEV12.md](DEV12.md)，本批实际样本见 [RESULTS.md](RESULTS.md)。只阅读和核表无需开机。

---

- **先查停交状态**：`python3 -B tests/hold.py`。不读取真实磁盘。显示问题见 [DISPLAY](DISPLAY.md)，两批各四次切换，不能按相同序号跨组拼接。新组含独立前端日志和校时，见 `tests/gui_paint.py`。核对 `tests/scan_meter.py` 返回码，正常关机不代表逻辑验收通过。
- [本轮启动记录](MEASUREMENTS.tsv) 汇总 14 个构建中有首尾摘要和正常关机记录的 87 次启动（62 次空盘副本、22 次承接前次关机输出、3 次预置合成素材）；`S5_generation` 是本次关机报告的代数，非逐项验收结果。另见 [两站点的 38 个检查点](WEB.tsv) 和[单标签/并发](NAVIGATION.tsv)。[另 3 次中断](INTERRUPTED.tsv)包括仅有中断记录的计数构建 `meter1`，不以成功重测覆盖。两表合计涉及 [15 个构建](BUILDS.tsv)。
- 开发诊断使用同一份未启动镜像的**独立拷贝**，不挂接或复用失败盘。`tests/low_ram.py` 要求专用低内存环境；`tests/pressure.py` 仍是文件系统用例。
- **合并版 `dial1`**：`finalink` 重测排字与编辑；`duo5` → `duo5cold` 核对两个测试来源（23+15）；`midnight1` 单独查跨年；`wavelog` 是独立前端的闪黑失败。只有带箭头的两个启动相接。[裁片索引](WINDOWS.tsv)的前 22 对为阴影改动、后 17 对为合并版，按矩形 RGB 比较，不以完整 PNG 摘要判断裁片。
- **仅核表**：`python3 -I -B tests/verify_records.py` 用标准库复核选定记录，包括 22 对关机输出到后续启动输入、39 对裁片摘要、网页开关、分组 P95 复查、时钟、图标和两批独立的闪黑记录。打印 STOP-SHIP 是正常输出。这不会重新执行试验或从原图、原始日志重新提取数据。

**以下摘录 0.11.0 测试路线供回归时查阅，应在旧版独立源码目录中使用该版的脚本、指纹和空盘，不与本版混搭。路径与坐标要按当前机器核实，不代表本批通过。**

## 0.11.0 · 如何复核一次操作

先看[基线实际跑了什么](https://github.com/SFGFDSD/Aster/blob/v0.11.0/docs/RESULTS.md)。这里是复测路线，不是全部通过的声明。使用**单独、关机、可信、可以丢弃**的测试盘。没有 WebKit 进程沙箱；避免接入实际业务网、访问外网或使用账号。开机后核对虚拟机的磁盘位置，再做破坏性测试。不要把虚拟机、网站数据库或原始日志上传。

## 环境与记法

在已解压的可信 `Source` 根目录、隔离的 Debian amd64 实验机执行，见 [BUILD.md](BUILD.md)。如手里只有整机，先按 [START.txt](START.txt)、[GUIDE.md](GUIDE.md)、[SITES.md](SITES.md)、[FOLD.md](FOLD.md) 直接操作即可。测试程序使用 Python 3.11+、QEMU x86-64 TCG、Pillow、NumPy 等；部分测试还用 `socat`、`openssl`、FFmpeg 和另备的可信样例。只开回环的隔离网络可避免意外外发。

```bash
set -eu
I=/lab/clean/Aster-0.11.0/Aster.vdi
T=$(mktemp -d /var/tmp/aster-check.XXXXXXXX)
python3 tools/verify.py --clean --profile --vm "${I%.vdi}.vbox" --system docs/SYSTEM.id "$I"
sha256sum "$I" >"$T/original.sha256"
```

- `I` 是未启动整机的只读参照，不拿它注册。自建盘另用自己的指纹。下面**每一行**用不存在的输出目录，按需选跑，复测另建 `T`。初始 VDI 容器约 300 MiB，写入操作还会增长，保留所有分支需要数十 GiB。不要使用 Python `-O`。先关闭其他试验服务器，尤其 8765–8768、8849、8855、8857，不要并发多个 UI 测试。
- **旧版**附表 `MEASUREMENTS.tsv` 每行一次试验启动。`end` 只标关机/断电，不标逻辑成功；`last_logged_commit` 是该轮最后一条提交消息，未必是复查所选代。`max_paints` 是页面绘制计数的采样峰值，不是帧率。`NAVIGATION.tsv` 的 `n` 表示页面序号、并存标签数或堆分配轮次，`-` 表示该次未记录。`POINTER.tsv` 裁片自尖端起取与屏幕相交的 13×21 外框，按行以 RGB 字节算摘要，窗外不推断箭头。
- `tests/driver.py` 启动独立拷贝，把 PS/2 事件发给真实客体，不在宿主绘制替代桌面。默认 1280×800。多步试验下一次以**上一步已关机的试验结果**为输入。工具使用合成标记、回环请求、只读磁盘核验和原始帧。部分页面有明确标注的测试探针，不能把这些路径称为未修改的线上环境。
- 看 `test.json` 的输入 SHA、参数，`actions.log` 的输入和截图顺序，`serial.log` 的时钟、内存与提交记录。慢机器可按脚本支持使用 `--pace`。若早于控件就绪，先查实际画面和命中再改脚本；不能只靠工具返回码。正常关机应有 `S5 request, forced=0`，但 S5 **只证明关机路径**。复查成品字节、他站与未选项。最后 `sha256sum -c "$T/original.sha256"`。

## 1　把历史数、页数和内存拆开

```bash
for mode in history off same tabs; do
  python3 tests/navigation_load.py "$I" "$T/$mode" "$mode"
done
```

`history` 同源单标签换路径，连续 100 次载入；15、49、50、51、75、100 时按键，之后逐步增加触碰过的 24 MiB 页。`off` 只关历史，`same` 重载同址，`tabs` 保留同址多标签。核对 `numbers.json`、实际请求数和关机后的历史文件长度。不要用关掉历史来代替关闭网站资料。挂住时同时看指针、时钟、按键回报、重绘和最近的卷提交，并保存最后一次成功动作。

## 2　普通页、权限与故障

```bash
python3 tests/ordinary.py "$I" "$T/regular"
CASE=quota BOOTS=2 python3 tests/ordinary.py "$I" "$T/quota"
python3 tests/profile_cut.py "$I" "$T/cut"
# 专用于上面 regular 路线的已写入样本；原样本不改，另做注入拷贝
python3 tests/profile_faults.py "$T/regular/2/test.vdi" "$T/faults" readonly database entries blocks
python3 tests/profile_matrix.py "$I" "$T/sites"
python3 tests/precision.py "$I" "$T/precision"
python3 tests/scope_tabs.py "$I" "$T/same-origin" 8857
python3 tests/rewrite.py "$I" "$T/rewrite"
```

1. `ordinary` 等 IDB 事务完成，比较读取内容、主动中止、刷新、关标签、关浏览器、隐私隔离及冷启动。`profile_cut` **只强制停止由脚本单独创建的 QEMU 子进程**，不模拟宿主硬盘损坏。`profile_faults` 只在克隆注入只读、结构错误、条目或块不足，核对没有页面请求、无替代写入、输入 SHA 不变。
2. `profile_matrix` 以回环服务器和 `socat` 映射两个客体地址，另有相同来源的独立应用；`precision` 使用 8765、8766。分别比较单项、类别、来源、引擎分组、清理并限隐私与单独撤销。验证 Cookie 的共享范围，不能按端口推定。
3. `scope_tabs` 放 18 个不同键、两个不同会话和占用中的 IDB。检查全部清单不代选、翻第二页、读详情、取消后资料仍在、只删 `item-09`、另一个标签未误清。再放一个过长键触发不完整清单，观察是否停用删除；检查挂起状态和稍后完成。`rewrite` 核对回读后重新写入提示和一次弹窗。两者均非线上聊天服务。
4. 如果已按构建说明保留 `WORK`，另跑 `python3 tests/secure_origin.py "$WORK" "$T/secure" 8849`。复制运行树后只给**本次实验盘**加本地测试 CA，服务器私钥留在临时宿主目录。核 `isSecureContext`、`persist()`、`persisted()`、`estimate()`、OPFS、Cache Storage、工作线程、重新载入和两次冷读。此盘不可分发；不能把 HTTP 结果当成 HTTPS。

## 3　右键、下载与原始网页

```bash
python3 tests/context_link.py "$I" "$T/link"
python3 tests/context.py "$I" "$T/handler" --ram 1080
python3 tests/payload.py "$I" "$T/payload"
python3 tests/downloads.py "$I" "$T/downloads" --ram 1500
python3 tests/pair.py "$I" "$T/pair" tab
python3 tests/pair.py "$I" "$T/installed" app --button
```

- `context_link` 用真实右键。核对目标路径、% 编码、查询、片段和原页按键；单独 Ctrl+T 仍为空白起始页。只在另备的 **0.10.1** 参照上加 `--baseline` 复核原故障。下载另核保存目录、名称、字节数与 SHA-256，取消不出成品，失败与重试分开。照片要看网页读出的 CRC 或画面，不能只看选择器的计数。
- 外部回放只用另备的、已获准本地测试的 JISHENGOS 单页副本，SHA-256 `4d2a532fa34d553db73878bd77b262a53f8ec29943c48538405b88ec5746d303`。不随 Aster 分发。不需要账号。`desktop_export` 还需将 CodeMirror 5.65.16 的 24 个资源依 `tests/cm5.sha256` 的路径放入同级 `cm5/`；在该目录用绝对路径 `sha256sum -c /path/to/Source/tests/cm5.sha256` 核对。编辑器仍由站点自己的代码和实际组件运行。

```bash
PAGE=/lab/fixture/index.html
python3 tests/menu_replay.py "$I" "$T/menus" "$PAGE"
python3 tests/desktop_export.py "$I" "$T/desk-export" "$PAGE"
python3 tests/pair.py "$I" "$T/real-pair" web --page "$PAGE"
python3 tests/saved_desktop.py "$WORK" "$T/desk-cold" "$PAGE" 8855
```

核对同一点 `contextmenu` 是否被页面取消、选区长度和后备次数；不记录剪贴板正文。`desktop_export` 用 17 B 无敏感资料比较两个入口。`saved_desktop` 仅写一次，余下探测只读该合成文件。CSP、回环、测试证书、离线依赖与记录探针不同于公网服务；生产系统没有这些替换。

## 4　外观、控件、文字、显示

```bash
python3 tests/presets.py "$I" "$T/styles"
python3 tests/railbench.py "$I" "$T/rails"
python3 tests/combos.py "$I" "$T/styles-saved"
python3 tests/prefs_readonly.py "$I" "$T/no-write"
python3 tests/field_focus.py "$I" "$T/text"
python3 tests/selection.py "$I" "$T/selection" --ram 1160
python3 tests/reflow.py "$I" "$T/modes"
python3 tests/typescreen.py "$I" "$T/pixels"
# 以下两行需要独立的 0.10.1 空盘，不能用旧机偏好代替
python3 tests/typescreen.py /lab/ref101/Aster.vdi "$T/pixels-old" --baseline
python3 tests/glyph_metrics.py "$T/pixels-old" "$T/pixels" "$T/edges"
```

看实际被点中的控件、工作区、字号回落、关机后的结构和 CRC。`railbench` 构造 24 个离线入口，测试六栏及溢出；不表示同时运行 24 个网页。`glyph_metrics` 以帧缓冲原图裁片比较，不重采样、不作视觉质量评分。另用 [VBOX](VBOX.md) 的步骤验收主机提示、四角、指针可见性、纯文字方向和重启；QEMU 不代替 VirtualBox 的这些项目。

## 5　TestTube 与整机工作流

`TESTTUBE` 只指向**已检查且可信**的本地 TestTube 根目录（含它自己的 `serve.py`、`js/`、`media/` 和 `images/`，脚本会导入其服务端模块）。不要指向网络或不明目录。每次只跑一项。下面第二、三条可因没有走完播放链而非零退出，保留该次目录，不覆盖或跳过失败断言。

```bash
SOUND=allow CLIP=lofi ROUTE=avc QUALITY=360 python3 tests/tube_guest.py "$I" "$T/avc" "$TESTTUBE"
SOUND=allow CLIP=alps ROUTE=mp4 QUALITY=480 python3 tests/tube_guest.py "$I" "$T/mp4" "$TESTTUBE"
CLIP=alps ROUTE=auto python3 tests/tube_guest.py "$I" "$T/auto" "$TESTTUBE"
python3 tests/tube_frames.py "$TESTTUBE" "$T/avc" "$T/avc-frames.json"
python3 tests/echo.py "$I" "$T/echo" --ram 1160 --pace 1.05
python3 tests/journey.py "$I" "$T/journey" --ram 1350 --pace 1.07
```

`result.json` 查尺寸、虚拟声卡波形、帧统计、请求和跳转、结束事件、无人工干预换片及进度。`samples.json` 查事件顺序，确认不把人工启动第二片算作自动播放。`tube_frames` 只用解码源帧作参照，对客体截屏遮掉中央控件和边缘再测色差；最低误差的时间位置不是精确展示时间，覆盖层可造成误配。音画完整性另验。`echo` 和 `journey` 分别测本地 IDB、目录作品、交换、重启和恢复。解压整套交付物后另跑 [DELIVERY.md](DELIVERY.md) 的 `handbook`。

**停止条件：** 丢失已确认资料、误删、损坏、整机卡死、黑屏或无法回退都先停止交付。保存未被改写的基线、问题副本、最后操作和核对结果；按 [TRANSFER](TRANSFER.md) 从副本回退。不要反复启动问题盘碰碰运气。
