# 夜航 0.12.0-dev.1 · 从原尺寸看起

> **STOP-SHIP · 这批整机不交付。** VirtualBox 独立前端仍闪黑。合并版四次切换中三次采到全黑，上一批为四次。[现场与复测](DISPLAY.md) · [交付边界](DELIVERY.md)。下文只作隔离开发和复测说明，不要替换旧机。

**独立开发机，未发布。** 保留 0.11.0 和整份旧机备份，先断开虚拟网线。WebKit 进程沙箱未启用，不要登录、粘贴密码或存放唯一副本。此版不迁移旧用户卷。先看 [第一次开机](START.txt)，各项证据看 [实测记录](RESULTS.md)。

## 不开机也能核对的五项复测

合并版编号是 `dial1`。离线对照页的文字来自 `finalink`，网页来自 `duo5`，两项均先核对同一批未启动盘的只读摘要。网页的 23 项和接续关机盘冷启的 15 项与上一批 [38 条记录](WEB.tsv)相同。另有一次模拟跨年、一次独立窗口切屏，后者失败，详见[显示故障](DISPLAY.md)。壁纸多分辨率、性能和视频另用不同测试批次，见[本轮记录](RESULTS.md)。

- 可以先点「看整帧」，切换版本与密度；检查数字、笔画、选区和控件的边缘。默认「原像素 1:1」按浏览器报告的设备像素比换算，不等于在另一设备上做过实体屏幕验收。
- [画面核对表](WINDOWS.tsv)末 17 对复核了 12 处文字／编辑状态与 5 处网页／F6 区域。相同只表示这些区域未随合并改动而改变，**不是**新字比 0.11.0 易读的结论。
- 下文是给隔离开发者的操作配方，不是可下载整机的安装步骤。不要打开已保全故障的实验机。

## 对着同一块屏幕试字

1. 先用 1280 × 800。VirtualBox 退出「缩放模式」、比例 100%，开「自动调整虚拟显示大小」。在 Aster 按左 Ctrl + 左 Alt + D 看实际宽高；左 Ctrl + 左 Alt + 0（数字行）可回到 1280 × 800。记录宿主 DPI、系统缩放和客体分辨率，三者不是一件事。
2. F3 新建便笺，输入文件名 `try.txt`，按 Tab 进入正文。先以默认大小读两分钟，检查「设置　便笺　器窗国目重　Il1 / O0 / 8B　臺灣香港」。看笔画和标点，试双击、拖选、剪切、Ctrl+Z、Ctrl+S，正常关机后再打开。不要用放大预览判断是否好读。
3. F6 → **外观 → 细调**。界面 100%、110%、120% 改变布局和设备字号；「文字大小」只调字。Esc 取消，回车应用。缩小到 1024 × 768 时会暂回 100%，放大后按保存的偏好恢复。网页另有缩放，先回到 100%。尝试「霜瓷」后可以回到「夜航黑」，不必改变任务栏或图标。保留外观三格组合。
4. 把**未缩放的客体帧**与宿主窗口截图分开比较。如果只有宿主发虚，记下主机缩放、窗口状态和像素，不要把图再手工锐化。截图中的外壳、便笺、WebKit 是客体真实输出，不是把网页字体贴在桌面上。

本软件使用小米 **MiSans 中文版 4.009**。正文是 `MiSans-Medium.ttf`，强调是 `MiSans-Semibold.ttf`，不是 Regular 文件假加粗。名称、OS/2 字重（380/520）和 Fontconfig 权重（80/180）不是同一量纲。保留独立的 DejaVu 等宽与中文回退。常规便笺由 15 改为 17 px，行间额外 6 px；小控件另按原级别分档。Pango 在实际缩放后直接以灰度轮廓绘制，度量与命中用同一排版，不再用旧 A8 增强层。WebKit 改默认字体而不改写站点指定的字体文件。许可随软件嵌入，见系统 `/system/fonts/MiSans-License.pdf` 与第三方说明。不要提取、改造或单独分发字体。

## 看背景，而不只是看设置小图

默认夜航以设计坐标重绘。夜空、月牙、树线、山脊、帆和水波由构建脚本在 3840 × 2400 生成，另出 2560 × 1600、1280 × 800 两层。F6 看到的是小预览；桌面按物理尺寸和显示方式选层，投影一次，先贴背景再画界面。16:9 下「铺满桌面」会裁去上下，「完整显示」会在左右留出底色。按 F12 隐藏窗口再切换密度，固定屏幕大小和铺图方式，看月缘、桅杆与山线。

另重绘焰沙、蓝调、霜光、叠岚至 2560 × 1600；远潮、像素湖、等高线、拼色、星影保留原件。自选图仍有安全解码上限。可以锁定背景或图标、另配任务栏。大母图不等于客体支持 4K，也不意味着十张原画全都重绘。

## F6 → 网页增强

先在两个合成站点上测试，勿用个人资料。以下开关在客体原生面板中，不需要安装外来程序。

| 入口 | 做什么 | 如何撤回 |
|---|---|---|
| 网页配色 | 跟随系统／浅色／深色，改变网页收到的 `prefers-color-scheme`。GTK 显示级偏好，多个视图共用；不响应它的白底网站仍可能为白色。 | 选回跟随系统。不是单站偏好。 |
| Dark Reader | 默认关闭。「随深色」随上述偏好；「常开」在浅色偏好下也尝试改变硬编码白底。点名称看来源、作用范围与权限。 | 地址左侧图标 → 本站暂停 Dark Reader。全局关闭和站点例外分开。 |
| 广告过滤 | 关闭／拦请求／含隐藏。第二档阻止部分网页内请求，第三档另隐藏部分占位。与「拦弹窗」无关。 | 只去掉隐藏可退到「拦请求」。本站暂停后，**先保存表单**再按 F5，已被拦的资源不会凭空回来。 |
| 阅读排版 | 内置只含 CSS 与范围声明的 `org.aster.Reading`。正文、列表和引用排版改变，不换网页字体。 | 关闭；或点名称 → 移除排版，确认后清除该模块的来源例外；重新装回时保持关闭，需再点开启。原件留在系统卷。 |
| 浏览器身份 | 默认 WebKit、Chrome 电脑、Chrome 安卓、自定义。最后一种只收 1–384 个可打印 ASCII，首尾不留空格。 | 先另存内容，选默认，F5。已发出的 HTTP 请求头不会改变。伪装 UA 不会带来 Chromium 功能、设备模拟或兼容性保证。 |

- 地址左侧菜单按**协议、主机、有效端口**定范围。全局关闭时也可只为本站开启。普通窗口保存至 `WebOptions`，最多 32 个来源，F6 → 网页增强 → 例外可查看；选「本站恢复全局设置」取消该站覆盖。隐私窗口不沿用普通窗口的例外，临时例外随窗口销毁。全局选择可同时影响普通和隐私窗口，不要在自定义 UA 里放个人信息。
- 独立应用、本地文件、星板不注入这些浏览器模块，也不套用浏览器模拟 UA。偏好色不同于脚本注入。使用 Ctrl+M 切换视频显示尺寸，不等于开始播放。右键优先交给页面自己的菜单。
- 「还原此页」与清理站点资料是两件事。前者重置这组 UA、开关、例外，后者处理网站数据。不能靠还原此页删除账户或网站存储。普通 Cookie、IndexedDB、LocalStorage、HSTS 等仍按引擎管理；HTTP 资源重验证缓存单独放在易失目录，关机丢弃。详见 [资料说明](SITES.md)。

## 技术边界

- WebKitGTK 2.54.3 / 4.1。Dark Reader 4.9.135 是原版 npm API，在 `Aster.Reader.1` 隔离世界处理 HTTP(S) 顶层 HTML。附加读取限定 HTTP(S)、CORS、无凭据、不跟随重定向。不是商店扩展，没有后台或同步。CSS 仍会改变共享的页面呈现，可能与部分站点样式冲突。
- AdGuard Base Optimized + Chinese 数据包含 EasyList 与 EasyList China。网络过滤器在宿主构建时预编译，用 WebKit 原生接口读取；可撤销的顶层用户样式从独立域名映射选择。按顶层主响应更新站点范围，不跟随子框架随意切换。页面跳转的主请求不会被倒回重新拦截。CSS 隐藏只覆盖顶层，异步脚本、复杂语法、部分例外和框架未完整支持。**不能推断真实广告拦截率或屏蔽视频插播。** 规则随系统固定，无后台自动更新；加载失败有提示，不宣称热升级失败可自动回滚。
- 只管理受信内置组件。没有任意扩展清单加载、运行权限授予、扩展页、后台工作线程、第三方扩展存储或 `chrome.*` API。不安装 CRX、XPI、外部脚本或本机二进制。内置包移除仅记录状态，卸载不会改只读系统分区。
- 站点数据存在并不表示引擎保证持久化；首次提交前、断电、配额、引擎回收、网络服务器状态和多个标签重写都需另查。旧机资料迁移不在范围。系统接口与容量见 [PRISM.md](PRISM.md)。

## 可信源码复测入口

仅在隔离环境、空 VM、临时新目录运行。准备同版源码和 Python 3.11+、QEMU、Pillow、NumPy、socat 等，见 [BUILD.md](BUILD.md)。以下是复测配方，运行会耗时并生成多个完整试盘；不要并行复用端口或只靠返回码判断播放。

```sh
set -eu
VM=/absolute/unused/Aster.vdi
LAB=$(mktemp -d)
python3 tools/verify.py --clean --system docs/SYSTEM.id "$VM"
python3 tools/provenance.py --disk "$VM"
python3 tests/typescreen.py "$VM" "$LAB/type" --extended
python3 tests/peek_focus.py "$VM" "$LAB/corner"
python3 tests/transition.py "$VM" "$LAB/transition"
python3 tests/low_ram.py "$VM" "$LAB/small" --ram 248
python3 tests/realwall.py "$VM" "$LAB/wall"
python3 tests/papers.py "$VM" "$LAB/ten" "$WORK/root/system/media"
python3 tests/latency.py "$VM" "$LAB/letters" --series --ram 1140
python3 tests/latency.py "$VM" "$LAB/extra-letters" --series --ram 1140 --breakdown
python3 tests/rollover.py "$VM" "$LAB/clock"
python3 tests/tab_art.py "$VM" "$LAB/art"
python3 tests/reader.py "$VM" "$LAB/first" first
python3 tests/reader.py "$LAB/first/test.vdi" "$LAB/cold" cold
python3 tests/inside.py "$VM" "$LAB/local"
python3 tests/passages.py "$VM" "$LAB/passages"
for k in long off same tabs; do python3 tests/navigation_load.py "$VM" "$LAB/$k" "$k"; done
python3 tests/cadence.py "$LAB/long" > "$LAB/cadence.json"
python3 tests/visit_timing.py "$LAB/off" "$LAB/same" > "$LAB/visits.json"
python3 tests/recent.py "$VM" "$LAB/recent"
BOOTS=2 python3 tests/ordinary.py "$VM" "$LAB/ordinary"
python3 tests/profile_matrix.py "$VM" "$LAB/matrix"
python3 tests/downloads.py "$VM" "$LAB/files" --ram 1400
```

`WORK` 只指向新构建目录。字形测量另需未改的 0.11.0 源码和两次标准 `typescreen.py` 输出：旧版使用旧脚本而不是这里的 `--baseline`；`--extended` 为上面单独的操作测试。用 `tests/ink_ab.py` 做同字号、两字型×两绘法；`tests/glyph_metrics.py` 比较发行默认尺寸；`tests/font_coverage.py` 核对码点，`tests/hint_replay.py` 重放提示方式。宿主重放不等于客体显示结论。外站视频不纳入一键测试；不登录、不绕过验证、不可把网络可达当成播放。

### 单独核对测量方法

- 不开 VM 就可以用 Python 3.11+ 从源码根目录执行 `python3 -I -B tests/verify_records.py`。它只重算已附统计表中的选定结果，不读取或改写虚拟盘，不是整机通过证明。`python3 -B tests/hold.py` 另查整机生成入口是否停交。
- `bash tests/shadow.sh` 比较同一宿主上原绘法与剪掉被实色窗口遮挡部分的绘法。`bash tests/minute.sh` 覆盖 12/24 小时和闰日格式。两项需要编译依赖，不是客体测试。`tests/world_identity.c` 是独立宿主探针，需匹配同版 GTK/WebKit 库和隔离显示，加载两段无网络本地文档，不是网页脚本。不要将内容管理器或 JavaScript 主世界替换为探针。
- `--series` 的按键观察含监控器和取屏开销。`--breakdown` 只能随它使用；固定该台客体启动时间，记录取屏区间，不改宿主时间。不得将两个方法的分位数混算。`rollover.py` 用另一个临时 RTC 过午夜，需要查看 `before.png` 和 `after.png` 的两个真实读数；像素同时变化不自动说明读数正确。
- `tab_art.py` 在两个本地端口提供不同颜色的链接图标。第 6 页没有相应的 PNG；需要看到回退图标。关闭隐私窗口后检查普通页的图标和历史顺序。不要把颜色阈值当作任意页面是否加载完成的判据。

### 复查本地播放，不使用真实账号

只在已核验的本地 TestTube 副本上做；脚本导入其中的 `serve.py`，不要对任意下载目录运行。测试机使用单独的新目录，不与其他虚拟机共用测试端口或抢占资源。四次运行都从未启动参考副本开始，观察实验只记录数据，不返回「流畅通过」。`tube_frames.py`、`tube_window.py` 的离线对照另需 ffmpeg，**在**客体退出后执行。`tube_guest.py` 的跳转断言可能失败，先保留 `result.json`、`samples.json`、画面、`serial.log` 和工作盘，不用脚本外层的成功覆盖它。

```sh
SOUND=allow CLIP=lofi ROUTE=avc QUALITY=360 python3 tests/tube_guest.py "$VM" "$LAB/t360" "$TESTTUBE" --continuous
python3 tests/tube_window.py "$TESTTUBE" "$LAB/t360"
SOUND=allow CLIP=alps ROUTE=mp4 QUALITY=480 python3 tests/tube_guest.py "$VM" "$LAB/t480" "$TESTTUBE" --continuous
python3 tests/tube_window.py "$TESTTUBE" "$LAB/t480"
```

另两个跳转实验按 [TESTS.md](TESTS.md) 的 TestTube 命令，不加 `--continuous`。输出目录不能与上面相同。真实外站试验不由这些脚本启动。
