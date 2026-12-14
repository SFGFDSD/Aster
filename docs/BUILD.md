# 从源码到干净磁盘 · 0.10.1

只用虚拟机不需要编译。构建目标是 **x86-64 客体**。在隔离的 Debian 13（trixie）amd64 构建机上从解压后的源码根目录运行。以下示例使用 Bash，除安装依赖外不要用 root。每次都建新的 `WORK`，绝不在个人 VM、源码、家目录或已用的临时树上覆盖生成。建议至少 4 GiB 可用内存、10 GiB 剩余空间，留存所有 UI 试盘需更多。目录名不要有空格。

## 准备宿主

```bash
set -euo pipefail
sudo apt-get update
xargs -r sudo apt-get install -y --no-install-recommends <tools/debian-build.txt
pkg-config --modversion webkit2gtk-4.1 gtk+-3.0 gstreamer-base-1.0
nasm -v; gcc --version; qemu-system-x86_64 --version
python3 -c 'import PIL,numpy; print(PIL.__version__,numpy.__version__)'
```

使用原生 GCC/binutils、NASM、Python ≥3.11、Pillow、NumPy 和 `qemu-img`。GTK3 必须有 Broadway 后端，WebKitGTK 为 GTK3 / 4.1 接口，并非 GTK4 的 6.0。测试受控 TLS 需要 `openssl`，部分测试要能访问本地临时端口。内核单独编译不需要 GTK。不要用 `python -O` 跑验收。

参考构建：Debian 13 amd64，GCC 14.2.0-19、GNU ld 2.44、NASM 2.16.03、Python 3.13.18、Pillow 13.0.0、NumPy 2.3.5、QEMU 10.0.13，GTK 3.24.49、WebKitGTK 2.54.3、GStreamer 1.26.2。实验室使用部分解包到单独前缀的头文件、链接库和工具；普通安装不设置 `H`、`L`、`LD_LIBRARY_PATH`、`PKG_CONFIG_PATH`。`debian-build.txt` 是包名清单，不是版本锁定文件；本次未在第二台新安装的机器上重装整套依赖。

## 路线 A · 本批实际使用的构建

准备官方 **0.8** 发行压缩包，在另一目录完整解压，使用从未启动的 `Aster.vdi`。参照 [BASELINE.md](BASELINE.md) 验证来源。不要用正在使用或曾经保存资料的个人盘。旧盘只提供已固定哈希的只读应用运行库、字体、CA、Tide/Ridge 与 Orbit 等资源；不沿用旧内核、旧桌面程序或个人区，宿主不执行输入盘内的程序。

```bash
set -euo pipefail
export WORK="$(mktemp -d /var/tmp/aster10.XXXXXXXX)"
export JOBS=2 SOURCE_DATE_EPOCH=1797033600
export BASE08=/path/to/clean08/Aster.vdi
sha256sum "$BASE08" > "$WORK/base.before"
python3 tools/verify.py --clean --system docs/BASE08.id "$BASE08"
bash tools/build.sh from08 2>&1 | tee "$WORK/build.log"
sha256sum -c "$WORK/base.before"
(cd "$WORK" && sha256sum -c SHA256SUMS)
python3 tools/verify.py --profile --vm "$WORK/Aster.vbox" --clean --system "$WORK/SYSTEM.id" "$WORK/Aster.vdi"
python3 tools/catalog.py "$WORK/Aster.vdi" > "$WORK/contents.tsv"
sha256sum "$WORK/kernel.bin" "$WORK/aster" "$WORK/aster.raw"
```

- `tools/base_runtime.py` 先对旧版前 601,448 个逻辑扇区做固定 SHA-256 比较，只提取系统区到新树。`Makefile` 生成 `kernel.elf`、`kernel.bin`，用 `-fmacro-prefix-map` 消除 lwIP 断言中的绝对 WORK 路径。`apps` 重编桌面、WebKit 接口和 GStreamer 声卡接收器。`skies.py` 计算程序壁纸，更新桌面文件和预览；本版不再打入拼音字表。所有图像来自本地绘制代码或基线的已有资源。
- `tools/disk.py` 用自研 `kernel/boot.asm`、新内核、只读运行时与空的个人区构造 `aster.raw`。`qemu-img` 转动态 VDI，逐逻辑扇区 compare 和容器检查，`tools/vm.py` 生成相对路径 XML。`verify.py` 独立核验。`WORK` 下的 `Aster.vdi` 和 `Aster.vbox` 是一组。不要直接启动它们，先复制整组。
- `SOURCE_DATE_EPOCH` 固定系统项时间而不改 RTC。
- 相同逻辑盘也会因新生成的 VDI UUID、机器标识和 MAC 令 `.vdi/.vbox` **整文件**哈希不同。不要手动抄 UUID。自建盘配套使用自己的 `SYSTEM.id`、`SHA256SUMS`。要比较参考内容可以执行 `cmp docs/CONTENTS.tsv "$WORK/contents.tsv"` 和 `cmp docs/SYSTEM.id "$WORK/SYSTEM.id"`，不同编译环境并不保证字节复现。

### 只对照这次修复后的参考构建

在同一终端、上述路线 A 完成后执行。以下是从交接源码重新构建并和制盘目录逐字节核对的产物，**不是**旧版桌面。`aster.raw` 是整块逻辑盘，不是 `.vdi` 容器。若有差异，保留两套结果，检查依赖、工具链及 `SYSTEM.id`，不要把自建盘当成验证过的附件。

```bash
(
  cd "$WORK"
  sha256sum -c - <<'ASTER_REFERENCE'
2b59e31dbbc04df656a61690098cbecf31f03111cc10b7b05d3cf92fa03761fd  kernel.bin
33f04bdabaed72cec3c84a550808e885649e5aba4707737514c8c171e267976c  aster
45e45d2e03fdbc3195aef19d528f705ee350d9530100bc95d478d08b89933fd4  libgstastersink.so
959a478e5fe04fe0ee79f517621155db77efca0238289f4dc098d95d411e9931  aster.raw
ASTER_REFERENCE
)
```

## 路线 B · 自行组装运行库，不依赖 0.8 盘

```bash
export WORK="$(mktemp -d /var/tmp/aster10all.XXXXXXXX)"
export JOBS=2 MESA_JOBS=1 SOURCE_DATE_EPOCH=1797033600
ffmpeg -hide_banner -encoders | grep -E 'libx264| aac '
python3 -c 'import mako, numpy, PIL'
bash tools/build.sh all 2>&1 | tee "$WORK/build.log"
```

`all` 依次执行 kernel、mesa、apps、media、stage、image。需要联网下载固定 SHA-256 的 Mesa 22.3.6 源包或预先放在该 WORK，编译 softpipe，无虚拟 3D 加速。lwIP 2.2.1+dfsg1 在源码包内另校验。`tools/runtime.py` 仅对可信的宿主开发包使用 `ldd`，挑选 WebKit 辅助进程、动态库、GStreamer 插件、字体、时区及 Debian Mozilla 证书，不把宿主内核或发行版根文件系统作为客户机。检查 `libgstopenh264.so`、`libgstfaad.so` 等确实来自对应软件包。**本次验证的是路线 A，未完整复测路线 B**；宿主升级可能令运行库依赖和许可索引过期。分发前必须更新台账并重新验盘。

## 定位源码与替换组件

| 文件 | 入口 |
|---|---|
| `kernel/vbox.c`、`kernel/clipboard.c`、`apps/integration.c` | 单屏尺寸建议、绝对坐标、HGCM 文字通道与会话设置 |
| `kernel/boot.asm`、`kernel/devices.c`、`kernel/net.c` | BIOS 引导，VBE/PS2/IDE/AC97，E1000 与 lwIP 适配 |
| `kernel/fs.c`、`kernel/io.c`、`kernel/locks.c`、`kernel/abi.c`、`api.h` | PrismFS、描述符、锁、系统调用和原生桌面 ABI |
| `apps/desktop.c`、`draw.c`、`preferences.c`、`editor.c`、`keyboard.c` | 合成、焦点、任务栏、设置、日历、文本选区、剪贴板和键盘 |
| `apps/files.c`、`archive.c`、`notes.c` | 原生文件工作台、按项 ZIP/复制、编辑器与照片 |
| `apps/web.c`、`browser.c`、`library.c`、`sites.c`、`webstore.c`、`favicon.c` | 引擎生命周期、本地目录授权、浏览器界面、记录与下载、应用身份与网站图标、原生 IndexedDB 与文本快照 |
| `tools/{disk,vm,prism,verify,transfer}.py` | 建盘、校验、两代格式与离线交换 |

在另一个源码副本中 `bash tools/icons.sh` 可从实际绘制路径再生成 42 份 SVG，内置图标用同源 Cairo 几何，独立应用的用户图标不在这套导出物中。`tools/wallpaper.py`、`tools/skies.py` 与 `tools/orbit.py` 分别生成本机背景、五款景观和时码影片。

替换动态库：在独立构建机安装修改后的开发包与运行包，保持 WebKitGTK、JavaScriptCore 与 Web/Network 进程匹配。需改变运行库时选路线 B，重新构建辅助程序和桌面；查看 `WORK/root` 内的库、插件和 ELF 依赖，更新 `third-party/`。可另行链接、调试和按组件条款替换；不对自建盘施加签名锁定。不要反复 `stage` 已保存资料的目录。`tools/provenance.py --disk ...` 专为检查本批固定台账，不会自动为不同版本背书。

## 复测顺序

每个测试都要用全新输出目录，完成后先读日志再看截图。`WORK` 既指构建目录也给故障测试提供目标对象，不能只拿一份旧内核凑。建议串行运行，临时路径尽量短（Unix monitor 套接字有路径长度限制）。下面是分项命令，不是预期全绿的脚本。若启用了 `set -e`，严格音频对照失败会中止命令串；保留退出码与录音，单独继续其余独立试验。只在前置步骤通过后才运行依赖它的测试。

```bash
export TMPDIR="$WORK"
I="$WORK/Aster.vdi"; T="$WORK/qa"; mkdir "$T"
python3 tests/prism.py "$WORK/kernel.bin"
python3 tests/faults.py "$WORK"
python3 tests/pressure.py "$WORK/kernel.bin"
python3 tests/wal.py "$WORK/kernel.bin"
python3 tests/tones.py "$WORK/kernel.bin" "$T/tones"
python3 tests/pcm_prime.py "$WORK/kernel.bin" "$T/prime"
python3 tests/migration.py "$I"
python3 tests/reflow.py "$I" "$T/reflow"
python3 tests/window_text.py "$I" "$T/window-text"
python3 tests/orbit_transport.py "$I" "$T/orbit-transport"
python3 tests/pair.py "$I" "$T/pair-tab" tab
python3 tests/pair.py "$I" "$T/pair-app" app
python3 tests/pair.py "$I" "$T/pair-tab-button" tab --button
python3 tests/pair.py "$I" "$T/pair-app-button" app --button
python3 tests/pair_guard.py "$I" "$T/pair-guard"
python3 tests/pair_changes.py "$I" "$T/pair-changes"
python3 tests/choosers.py "$I" "$T/other-choosers"
# 若构建机允许非特权网络名字空间，可仅开回环，测真实 HTTP 表单
unshare -Urn sh -c 'ip link set lo up && exec python3 tests/form.py "$@"' - "$I" "$T/form"
# 另可用 dev.2 的 echo.py 产生的纯测试盘跑 tests/previous.py OLD "$I" "$T/previous"
python3 tests/desktop.py "$I" "$T/desktop" --media
python3 tools/analyse.py --log "$T/desktop/write/serial.log" --wav "$T/desktop/write/orbit.wav"
python3 tools/orbit_qemu.py "$I" "$T/desktop/write/orbit.wav"  # 仅限参考 Orbit 片
python3 tests/journey.py "$I" "$T/journey"
python3 tests/usage.py "$T/journey/work/test.vdi"
python3 tests/churn.py "$T/journey/work/test.vdi" "$T/churn"
for suite in workbench workspace conflicts titles retention guard limit_ui selection readonly context recovery_ui draft upgrade replica echo appstate variants focus latency; do
  python3 tests/"$suite".py "$I" "$T/$suite"
done
python3 tests/receipts.py "$T/workspace" --edited "$T/journey"
# 临时自签 TLS 与 HTTP 合成站：确保 127.0.0.1 的 8765、8766、8767、8768 空闲
for suite in downloads continuity identity reserve tabs indexed; do
  python3 tests/"$suite".py "$I" "$T/$suite"
done
# 上一步完成后才能使用其专用合成盘。不能代入私人盘：
python3 tests/store_restore.py "$I" "$T/indexed" "$T/store-restore"
# 同一段 Orbit 的双流 MSE。实际输出包括播放结果和独立的严格音频对照。
python3 tests/media_source.py "$I" "$T/dual" --pace 1.12
python3 tools/analyse.py --log "$T/dual/serial.log" --wav "$T/dual/orbit.wav"
python3 tools/orbit_qemu.py "$I" "$T/dual/orbit.wav"
python3 tests/orbit_frames.py "$I" "$T/desktop/write" "$T/dual"
```

这些测试在 QEMU 的一次性盘副本上注入 PS/2 和读屏，从 1280×800、默认主题和输入速度开始；reflow 会切换实际模式和外观比例；网页初始化过慢可使用脚本 `--pace` 选项，不能删除断言来换取通过。`draft.py` 有一台故意终止的模拟器。`faults.py` 使用单独链接的错误注入内核，冷读换回正式内核。`python3 tests/rollback.py "$BASE08" "$T/old-pair" --create` 可在 0.8 **空盘副本**内通过 PS/2 新建两份测试文档。`python3 tests/upgrade.py "$I" "$T/upgrade-real" --old "$T/old-pair/test.vdi"` 测迁移；`python3 tests/rollback.py "$T/old-pair/test.vdi" "$T/back08"` 回到旧盘另一副本上核查。`upgrade.py --old` 只接受实验室专门准备的两篇便笺样盘，不是迁移入口。`tests/export.py` 仅用两代有效的 0.8 v1 测试盘。

`selection` 逐字节核对网页和便笺之间的中英互贴、左右拖选、跨行、撤销、地址栏片段、大小写和文件剪贴板。`context` 用普通 HTML 自测右键完整事件、自动 SVG 和手选。`focus` 验证 Shift 选区和切窗。`readonly` 验只读预览、组合字符与 CRLF。`tests/previous.py` 仅用对应 dev.2 或 dev.1 版本的 `echo.py` 生成的合成 `write/test.vdi` 做第一参数，第二参数是 0.10.1 未启动参考 VDI，第三参数是新目录；它会启动新机并录屏，不要传个人盘。

`indexed` 同时验证 `link rel=icon` 的 PNG、缺省 `/favicon.ico`、数据清理及卸载。它在 8765 建仅限回环的 HTTP 样例，检查同源应用、普通与隐私环境、事务完成、回滚、超限、真冷读和清理；需要 Python 的 sqlite3 模块。不要并行运行其他占用相同端口的试验。`store_restore` 从 `indexed/work` 的 S5 副本进行全卷导出、预演及同版 `rebuild`，核对文件树后从新机读回两条记录。`replica` 验本地改名和换来源，`echo` 从 `examples/IndexedDB.html` 做单页演练。`wal` 在 384 MiB 的另制小盘上验证易失共享索引、持久 WAL、附件复制和拒绝忙时清理。仅针对 WebKitGTK 2.54.3 / 4.1 的目录和预算行为；升级库必须重走这些测试，不能只看构建通过。

`guard` 首先制造满条目副本，测试仅对演练中的新文档显式放弃未保存内容，不能换成私人盘。`recovery_ui` 在程序自己刚创建的双代试盘上破坏头校验。`latency` 的耗时包括 PS/2、虚拟机、截屏或日志轮询，不是 `fsync` 的内核剖析时间。`media_source` 从盘内样片临时分轨封装，不向外下载。`orbit_qemu` 对齐失败时请记录实际偏差，不能通过挑换片段或每秒重新对齐来宣布通过。

可选外站 `python3 tests/network.py "$I" "$T/network" --online`，需明确接受访问第三方网络的影响；默认不点击。`--play` 尝试一次带元数据和画面检查的正常播放键，不跳转时码。片长只匹配记录过的 219.166、219.196 或 220.000 秒，移动鼠标前后及画面不符合就不点；默认继续录 42 秒，可加 `--observe 120`。保留结果在自己机器，**不要发布第三方帧、录音、网址参数或用过的盘**。`tools/check_orbit.py` 针对旧的 48 kHz DMA 取样格式，不拿它替代 QEMU 的 44.1 kHz WAV 统计。


## 核对交付包

生成脱敏的数值记录：`python3 tests/evidence.py summary "$T/desktop/write" "$T/desktop.json"`。它只处理一台 `driver.py` 的运行目录，不会收集图像或录音；含媒体时另保留播放测试的检查日志。外站绝不打包图片、WAV、网络日志或磁盘。

附件生成顺序、从 0.10.0 空盘增量重组 0.10.1、解压和 `tests/handbook.py` 复测见 [DELIVERY.md](DELIVERY.md)。检查录音可用 `python3 tools/orbit_qemu.py /path/to/Aster.vdi /path/to/orbit.flac`（读取 FLAC 另装 `python3-soundfile`）。这是基于盘内指定片源的一次全段比较，不能拿任意影片替换参考；自建片可能不同。`tests/tones.py` 使用相同内核但**另一块最小裸盘**。验证源档另需 `sqv` 与可信 Debian 密钥环，见 [第三方说明](../third-party/README.md)。
