# 从源码到干净磁盘 · 0.11.0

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
export WORK="$(mktemp -d /var/tmp/aster11.XXXXXXXX)"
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

- `tools/base_runtime.py` 先对旧版前 601,448 个逻辑扇区做固定 SHA-256 比较，只提取系统区到新树。`Makefile` 生成 `kernel.elf`、`kernel.bin`，用 `-fmacro-prefix-map` 消除 lwIP 断言中的绝对 WORK 路径。`apps` 重编桌面、WebKit 接口和 GStreamer 声卡接收器。`skies.py` 计算程序壁纸，更新桌面文件和预览；本版不再打入拼音字表。`artwork/source/` 的 Bits、Map、Pop、Orbit 四张 PNG 及相应预览进盘，均为原选样素材。`Tide.png` 与 `Inlet.png` 是不同壁纸；不要以 `Orbit.png` 替代同名影片。
- `tools/disk.py` 用自研 `kernel/boot.asm`、新内核、只读运行时与空的个人区构造 `aster.raw`。`qemu-img` 转动态 VDI，逐逻辑扇区 compare 和容器检查，`tools/vm.py` 生成相对路径 XML。`verify.py` 独立核验。`WORK` 下的 `Aster.vdi` 和 `Aster.vbox` 是一组。不要直接启动它们，先复制整组。
- `SOURCE_DATE_EPOCH` 固定系统项时间而不改 RTC。
- 相同逻辑盘也会因新生成的 VDI UUID、机器标识和 MAC 令 `.vdi/.vbox` **整文件**哈希不同。不要手动抄 UUID。自建盘配套使用自己的 `SYSTEM.id`、`SHA256SUMS`。要比较参考内容可以执行 `cmp docs/CONTENTS.tsv "$WORK/contents.tsv"` 和 `cmp docs/SYSTEM.id "$WORK/SYSTEM.id"`，不同编译环境并不保证字节复现。

### 对照本批候选的逻辑内容

在同一终端、上述路线 A 完成后执行。相同工具链、不同目录从头生成的内核、桌面、声卡接收器、逻辑盘和系统目录已逐字节核对。`aster.raw` 是整块逻辑盘，不是 `.vdi` 容器。若有差异，保留两套结果，检查依赖、工具链及 `SYSTEM.id`，不要把自建盘当成验证过的附件。

```bash
(
  cd "$WORK"
  sha256sum -c - <<'ASTER_REFERENCE'
2ec91a5561e76da067721630a55b35b5a8d807e689cdb4f6e0eed01aa63a7689  kernel.bin
c9c89980cb6e49655b948a8544c19093551cf07a91a5da1ede26055485559ffa  aster
45e45d2e03fdbc3195aef19d528f705ee350d9530100bc95d478d08b89933fd4  libgstastersink.so
0be720f682ec52200711cf390878e84c11fd83d2c694855fd2e3231f37a7421a  aster.raw
ASTER_REFERENCE
)
```

## 路线 B · 自行组装运行库，不依赖 0.8 盘

```bash
export WORK="$(mktemp -d /var/tmp/aster11all.XXXXXXXX)"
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
