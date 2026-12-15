# 从源码到干净磁盘 · 0.12.0-dev.1

> **STOP-SHIP · 这批整机不交付。** VirtualBox 独立前端仍闪黑。合并版四次切换中三次采到全黑，上一批为四次。[现场与复测](DISPLAY.md) · [交付边界](DELIVERY.md)。下文只作隔离开发和复测说明，不要替换旧机。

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

## 两条路线都需要的新增输入

先阅读 [本版嵌入材料](../third-party/README.md) 和各自使用条款，尤其是 MiSans 字体协议。不能接受就不要构建。先在独立可信目录准备以下**未修改**文件，设 `export ASTER_INPUTS=/absolute/path/to/the-inputs`。保持 `ASTER_FETCH` 未设，构建不自动下载这三项。允许主动联网的临时环境可选择 `export ASTER_FETCH=yes` 取缺项，遇上游变动停止，不跳过摘要。包名、官方 URL、SHA-256 见 `tools/embedded.py`。

- `MiSans.zip` 与 `MiSans-License.pdf`（后者为小米官方《MiSans字体知识产权许可协议》原文件在输入目录中的名称）；不要在源码或还原工具中另放字体副本。
- `darkreader-4.9.135.tgz`，npm 上游原包。只读出 `darkreader.js` 和许可证，不运行安装脚本。
- `third-party/filter-source/` 已包含两份 XZ 原表与许可。`content_rules.py` 分开转换；`compile_rules.c` 在**宿主**利用同一 WebKitGTK 2.54.3 编译并读回两种语法。入盘的是原生请求文件、隐藏映射及独立的原始材料与转换源码。先检查 `pkg-config --modversion webkit2gtk-4.1`，若更换编译格式或输入，还要更新并复核运行时摘要与回归测试。不要在工作机上放宽信任检查。

## 路线 A · 本批实际使用的构建

准备官方 **0.8** 发行压缩包，在另一目录完整解压，使用从未启动的 `Aster.vdi`。参照 [BASELINE.md](BASELINE.md) 验证来源。不要用正在使用或曾经保存资料的个人盘。旧盘只提供已固定哈希的只读应用运行库、字体、CA、Tide/Ridge 与 Orbit 等资源；不沿用旧内核、旧桌面程序或个人区，宿主不执行输入盘内的程序。

```bash
set -euo pipefail
export WORK="$(mktemp -d /var/tmp/aster12.XXXXXXXX)"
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

- `tools/base_runtime.py` 先对旧版前 601,448 个逻辑扇区做固定 SHA-256 比较，只提取系统区到新树。`Makefile` 生成 `kernel.elf`、`kernel.bin`，用 `-fmacro-prefix-map` 消除 lwIP 断言中的绝对 WORK 路径。`apps` 重编桌面、WebKit 接口和 GStreamer 声卡接收器。`skies.py` 从设计坐标按分辨率计算夜航高清母图及派生层、四幅风景，更新桌面文件和预览；构建时核对夜航 1× 与 2× 层的 BGRX 直读缓存和 PNG 解码结果，额外占用 20,480,000 字节；本版不再打入拼音字表。`artwork/source/` 的 Bits、Map、Pop、Orbit 四张 PNG 及相应预览进盘，均为原选样素材。`Tide.png` 与 `Inlet.png` 是不同壁纸；不要以 `Orbit.png` 替代同名影片。
- `tools/disk.py` 用自研 `kernel/boot.asm`、新内核、只读运行时与空的个人区构造 `aster.raw`。`qemu-img` 转动态 VDI，逐逻辑扇区 compare 和容器检查，`tools/vm.py` 生成相对路径 XML。`verify.py` 独立核验。`WORK` 下的 `Aster.vdi` 和 `Aster.vbox` 是一组。不要直接启动它们，先复制整组。
- `SOURCE_DATE_EPOCH` 固定系统项时间而不改 RTC。
- 相同逻辑盘也会因新生成的 VDI UUID、机器标识和 MAC 令 `.vdi/.vbox` **整文件**哈希不同。不要手动抄 UUID。自建盘配套使用自己的 `SYSTEM.id`、`SHA256SUMS`。要比较参考内容可以执行 `cmp docs/CONTENTS.tsv "$WORK/contents.tsv"` 和 `cmp docs/SYSTEM.id "$WORK/SYSTEM.id"`，不同编译环境并不保证字节复现。

### 对照本批候选的逻辑内容

在同一终端、上述路线 A 完成后执行。参考批次 `dial1` 的固定指纹如下。内核与 `pier2` 相同。初次制盘时重新编译桌面及接收器，重用已校验的运行时、媒体和内核，在其独立副本上制盘。之后在同一台构建机另起空目录，从本地 `06a6b4d` 重编至逻辑盘，未下载新依赖或启动客体。四项哈希均相同；系统清单相同，逐扇区比较相同。范围见[独立复编记录](RESULTS.md)。`aster.raw` 是整块逻辑盘，不是 `.vdi` 容器。若有差异，保留两套结果，检查依赖、工具链及 `SYSTEM.id`，不要把自建盘当成验证过的附件。

```bash
(
  cd "$WORK"
  sha256sum -c - <<'ASTER_REFERENCE'
5852c2e2f9707586c1e9752bc7528f0e23eaa93ed93a44e68745897968955435  kernel.bin
e72b5d64009dbcea0b626a1d879afcec6b71961068ef65e0c1954a7fa72cdad0  aster
45e45d2e03fdbc3195aef19d528f705ee350d9530100bc95d478d08b89933fd4  libgstastersink.so
459d857afe18eb0bc76e42c4d28ea80acdf3ea3030221a4764a271c4d1379e3f  aster.raw
ASTER_REFERENCE
)
```

## 路线 B · 自行组装运行库，不依赖 0.8 盘

```bash
export WORK="$(mktemp -d /var/tmp/aster12all.XXXXXXXX)"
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
| `apps/enhance.c`、`apps/reading/` | 站点例外、隔离脚本、用户样式、原生内容过滤、UA 与内置管理 |
| `apps/looks.c`、`shelf.c`、`atlas.c` | 外观预览和组合；任务栏和启动台命中；Cairo 图标与分尺寸缓存 |
| `apps/profile.c`、`rules.c`、`vault.c`、`inspect.js` | 普通浏览资料、来源规则、回读、命名隔离世界中的条目访问 |
| `tools/{disk,vm,prism,verify,transfer}.py` | 建盘、校验、两代格式与离线交换 |

### 重新生成图标和清单桥接代码（可选）

**普通编译直接使用已跟踪的 `.inc`**。要改矢量母稿或隔离脚本，在另一份可信的源码副本操作。附加依赖为 `nodejs`、`python3-fonttools`；参考 Node.js 20.20.2、fontTools 4.69.1。工具会执行本仓库受控的 JS 母稿，勿替换为不可信输入。先在未修改副本做一次复现：

```bash
sha256sum apps/atlas.inc apps/inspect.inc > "$WORK/generated.sha256"
python3 tools/vector.py
python3 tools/bridge.py
sha256sum -c "$WORK/generated.sha256"
bash tools/icons.sh
```

- `artwork/source/atlas.js` → `tools/vector.py` → `apps/atlas.inc`。288 项渲染输入、149 个去重结果、603 个形状。11 组矢量风格对照大小档和明暗；「原版混合」及未覆盖的系统类别走原生参数化图形。`apps/atlas.c` 最多 144 个图块，按风格、类别、实际像素和必要的明暗档缓存，低于 27 像素用小图分支。客体桌面不执行 JS 来画图标。
- `apps/inspect.js` → `tools/bridge.py` → `apps/inspect.inc`。普通站点清单只返回名称和可取得的元数据。不要用页面主世界脚本代替它，更不要直接更改 WebKit 数据库文件。
- `tools/icons.sh` 调用同一原生绘制路径，仅导出「原版混合」和控件的 42 份 SVG 参考，不是反向加载器；不会接触用户的站点图标。`wallpaper.py`、`skies.py` 和 `orbit.py` 分别用于旧背景、五款景观和本机测试影片。

替换动态库：在独立构建机安装修改后的开发包与运行包，保持 WebKitGTK、JavaScriptCore 与 Web/Network 进程匹配。需改变运行库时选路线 B，重新构建辅助程序和桌面；查看 `WORK/root` 内的库、插件和 ELF 依赖，更新 `third-party/`。可另行链接、调试和按组件条款替换；不对自建盘施加签名锁定。不要反复 `stage` 已保存资料的目录。`tools/provenance.py --disk ...` 专为检查本批固定台账，不会自动为不同版本背书。

## 复测顺序

1. 从空 `WORK` 完成路线 A 的生成与核对，记录自己的 `SYSTEM.id`、`SHA256SUMS`、编译器和依赖版本。不要为了让检查通过而把交付参考哈希换成自己的。
2. 在可信源码根，按 [TESTS.md](TESTS.md) 选独立、可丢弃的副本实测。`tests/driver.py` 用 QEMU 的 PS/2 和真实客体截屏，不自动得到 Windows、扬声器或硬件虚拟化验收结果。`[profile] fence` 和 `Prism commit` 不等于页面语义已核对。
3. 重新打包只适用于原始参考盘，**不**是向旧机写入的步骤。见 [DELIVERY.md](DELIVERY.md)。生产或公开分发前另行审查第三方来源、许可和使用范围。
