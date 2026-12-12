# Aster 0.8 · 从源码到可启动磁盘

**只想体验？** 使用单独发布的虚拟机包，解压后打开 `Aster.vbox`，不需要 Debian、编译器、Python 或 QEMU。此页是给开发者的。

## 1. 宿主与依赖

在隔离的 **Debian 13 trixie amd64** 构建机操作。建议预留 8 GiB 以上工作空间、至少 4 GiB 内存。构建仅支持本机 x86-64 GNU 工具链，不是交叉编译。命令均从源码根目录执行。使用 `bash`，不要以 root 身份运行构建；只有下面两条 apt 命令需要管理员权限。若从 ZIP 解压后丢失可执行位，用 `bash tools/build.sh` 即可。

```bash
sudo apt-get update
xargs -r sudo apt-get install -y --no-install-recommends < tools/debian-build.txt
# 检查主要接口与媒体编码器
pkg-config --modversion webkit2gtk-4.1 gstreamer-base-1.0
gcc --version | head -1
nasm -v
ffmpeg -hide_banner -encoders | grep -E 'libx264| aac '
python3 -c 'import PIL, numpy, mako; print(PIL.__version__, numpy.__version__)'
```

`tools/debian-build.txt` 是工具、开发库、运行插件及测试工具的包名清单。需启用 Debian 主仓库和对应安全更新仓库。GTK3 必须带 Broadway 后端，WebKitGTK 为 **4.1 接口 / GTK3**（不要替换成 GTK4 的 6.0 接口）。GStreamer 的 good、bad、base 三组插件缺一不可。例如 `libgstopenh264.so`、`libgstfaad.so`、`libgstsubenc.so`、`libgstisomp4.so` 必须存在。Python 工具建议 3.11+；Meson 使用的 Python 也必须能导入 Mako。

本次使用 Debian 13 amd64 宿主和部分本地解包的 Debian 运行库及头文件，GCC 14.2.0、NASM 2.16.03、Python 3.13.18、Meson 1.7.2、FFmpeg 7.1.5、QEMU 10.0.13。上面是标准系统安装路径；本次已核对 49 个包名在对应 apt 索引中存在，未在第二台全新 Debian 机器逐条安装复跑。常规安装请不要设置本地实验用的 `H`、`L`、`LD_LIBRARY_PATH`、`PKG_CONFIG_PATH`。

## 2. 构建

```bash
# 使用新的、短的、不带空格的目录。不要把 WORK 指向源码或家目录。
export WORK="$(mktemp -d /var/tmp/aster.XXXXXXXX)"
export JOBS=2 MESA_JOBS=1
bash tools/build.sh all 2>&1 | tee "$WORK/build.log"
# 如果用了管道，请检查 bash 的退出状态，或先执行 set -o pipefail。
(cd "$WORK" && sha256sum -c SHA256SUMS)
python3 tools/verify.py --clean --vm "$WORK/Aster.vbox" --system "$WORK/SYSTEM.id" "$WORK/Aster.vdi"
```

`all` 按以下次序执行。也可将末尾 `all` 换成某一阶段，记得使用相同的 `WORK`。

| 阶段 | 动作和产物 |
| --- | --- |
| `kernel` | 核对并解开随附 lwIP 源码，用 Makefile、NASM、GCC、ld 生成 `kernel.elf`、`kernel.bin`。不需要 WebKit 或 Mesa。BIOS 两阶段引导器要等镜像尺寸已知才汇编。 |
| `mesa` | 取得 Mesa 22.3.6 源码并核对哈希。仅编译软件渲染所需子集，禁用 LLVM、Vulkan、GLX 和平台窗口系统；安装在 `WORK/soft`，不修改宿主的显卡库。已有对应的 `soft/usr/lib/x86_64-linux-gnu/dri/swrast_dri.so` 会复用。 |
| `apps` | 本地桌面、浏览器、显示控制端、键盘映射和文件管理器编为 `aster`，声卡插件为 `libgstastersink.so`。这两个文件通过 Aster 原生系统调用与内核交互，不应在宿主当桌面程序运行。 |
| `media` | 由 Python、NumPy、Pillow 生成壁纸、动画帧与立体声配乐；FFmpeg 编码本地 16 秒 Orbit，未取得网络视频。 |
| `stage` | 构造独立的 `WORK/root` 应用树。`runtime.py` 从可信的构建机库经 `ldd` 收集动态依赖，另放入 WebKit 辅助进程、插件、字体、MIME 数据、时区和证书；`runtime.tsv` 是这次构建的来源路径记录。重跑会替换先前的暂存树。 |
| `image` | `disk.py` 汇编引导器并创建 `aster.raw`，用 `qemu-img` 转 VDI，逐扇区 compare，产生含匹配磁盘 UUID 的 `.vbox`。执行结构、空白文档区、固定区域 SHA-256 和 `qemu-img check` 检查。 |

只测试内核时，依赖可缩减为 GNU 编译/链接工具、Linux 用户态接口头、NASM、tar、xz、Python 3 和 QEMU x86 系统仿真器（含 SeaBIOS）：

```bash
export WORK="$(mktemp -d /var/tmp/aster-kernel.XXXXXXXX)"
bash tools/build.sh kernel
python3 tests/prism.py "$WORK/kernel.bin"
```

这里读取宿主系统头来取得 ELF、系统调用号和数据结构，内核使用 `-ffreestanding`，不链接 Linux 内核或宿主 libc。lwIP 在内核中静态编译，授权声明见 `third-party/lwIP-COPYING.txt`。

### 外部源码与版本

* lwIP 2.2.1：`third-party/lwip_2.2.1+dfsg1.orig.tar.xz`，SHA-256 `83729c274c499d3348e9fbbe043a3113f3fa8953e7efddc7c21c7fcbb1f2b7b1`。
* Mesa 22.3.6：`https://deb.debian.org/debian/pool/main/m/mesa/mesa_22.3.6.orig.tar.gz`，SHA-256 `737cb8e5d380ce1a0ad01fb8b74db7f27303435c353e753d2302e8cf3927bad2`。可预放到 `WORK/mesa_22.3.6.orig.tar.gz`。正式盘复用了先前由同一源码和配置生成的 `soft` 子树。
* `third-party/packages.tsv` 列出这次盘的组件、二进制版本、源包、源版本和源码索引。`third-party/files.tsv` 为文件到组件的映射。WebKitGTK 和 JavaScriptCore 同为 `2.54.3-1~deb13u1`，GTK 为 `3.24.49-3`，GStreamer 为 `1.26.2` 系列。**不是从头编译 WebKit，也不是自编 H.264 / AAC 解码器**。先前 2.52.6 曾在无 AVX 仿真中出现 SIGILL，不建议降回该版本。
* 有匹配的 `deb-src` 索引时，可在单独目录执行 `apt-get source 'webkit2gtk=2.54.3-1~deb13u1'` 等命令取得对应源包。仓库滚动后，按表中的源版本和快照索引找回匹配版本。不要混用不同发行版的 WebKit 辅助进程和核心库，或关闭签名验证。
* `xz -dc third-party/NOTICES.txt.xz` 可查看本次运行库的声明和公共许可文本，盘中是 `/system/ThirdParty.txt`。源码包包含本项目源码和 lwIP，不包含所有 Debian 源包或 Mesa 压缩包。若重新发布二进制，按实际构建重新核对许可证、对应源码的提供义务以及所在地区的编解码授权；版本表和网址不能替代这些义务。

### 更换组件或调试

对应用改动：`bash tools/build.sh apps` → `bash tools/build.sh stage`。只改 HTML 时重跑 `stage` 即可。替换 GTK/WebKit 或其他动态库时，安装 ABI 兼容的构建和头文件，再编译并暂存；需要手工替换时，在 `stage` 之后、`image` 之前向新暂存树提供同名 SONAME 文件，并更新新增依赖、许可和辅助进程。系统没有签名锁定，用户可重链接、替换或为调试自己的库改动进行逆向分析。不要删除 `--export-dynamic`，键盘映射通过这两个导出函数连接 GTK3。内核要跟踪系统调用时，用新的 `WORK` 运行 `TRACE=1 bash tools/build.sh kernel`，避免复用旧的增量对象。

**重新生成盘时不要覆盖用过的文件**。`image` 阶段会拒绝已有的 `aster.raw`、`Aster.vdi` 或 `Aster.vbox`。换工作目录或先整体移走并备份磁盘、配置、哈希、快照和用户数据。只在自己的临时副本上实验。重建会生成新 UUID，工具链、文件时间、字体、证书和库版本也可能不同；这里提供的是操作步骤与本次哈希，不承诺逐字节可复现。分发盘的 `docs/SYSTEM.id` 不适用于自建盘，请使用新生成的 `WORK/SYSTEM.id`。

### 为什么换了构建目录后内核哈希不同？

lwIP 的断言把 `__FILE__` 写进只读区，路径长度不同会影响指令中的地址。分发前从项目 ZIP 的另一目录重编，默认结果因此不同。要在**相同的工具链**上比较本次 `kernel.bin`，可在已经跑过 `kernel` 阶段的临时构建目录，用 GCC 仅映射诊断字符串前缀，并强制重新编译：

```bash
make -B --no-print-directory WORK="$WORK" CC="gcc -fmacro-prefix-map=$WORK=/var/tmp/neb/r8" -j1 kernel
sha256sum "$WORK/kernel.bin"
# 这次的结果：fb7c71998e088a56700a67199247b8a26433cc6d66a48afea18b30e4eae8898e
```

右边的 `/var/tmp/neb/r8` 是本次原始断言字符串的前缀，**不需要也不应在本机创建该目录**。`WORK` 应当用真实的绝对路径。上面仅用于比较，不是正常运行所需的参数。另用 `objcopy -O binary -j .text` 对比过两次编译的桌面和音频插件代码段；调试信息及整文件不一定相同。实测见证据包 `release/recompile.log`。不以此保证换工具链后的产物哈希。

## 3. 复测

`tests/desktop.py` 用 QEMU TCG 的虚拟 PS/2 键盘和鼠标操作干净 VDI 的**临时副本**。默认无网卡，无桌面显示要求。第二个参数必须是新目录，准备约 500 MiB 临时磁盘空间；`/tmp` 较小时可把 `TMPDIR` 指向磁盘上的工作目录。`--media` 额外测试本地解码、音频输出及播放结束。

```bash
TMPDIR="$WORK" python3 tests/desktop.py "$WORK/Aster.vdi" "$WORK/qa" --media
python3 tools/analyse.py --log "$WORK/qa/write.log" --wav "$WORK/qa/orbit.wav"
```

另有独立的命令行导出测试。用测试虚拟机保存两次非空便笺，在两次提示保存成功后正常关机，取其独立测试磁盘（无快照）。在源码根目录执行 `TMPDIR="$WORK" python3 tests/export.py /path/to/UsedTest.vdi`。脚本要求两个有效的 v1 提交区，自动复制磁盘到临时目录，检查编号文件、内容与 SHA-256、拒绝覆盖、回退及双区损坏，最后复核输入哈希。**不要使用有个人数据的盘**。分发的清洁盘上没有已提交的文档，不能直接运行此项。

手动比较网络和浏览器时，使用**副本**，在有图形桌面的宿主执行（需有 QEMU 图形模块，例如 Debian 的 `qemu-system-gui`）：

```bash
mkdir "$WORK/manual"
cp "$WORK/Aster.vdi" "$WORK/manual/Test.vdi"
cd "$WORK/manual"
qemu-system-x86_64 -machine pc,accel=tcg -cpu Nehalem,+rdrand -smp 1 -m 2048 \
  -vga std -drive file=Test.vdi,format=vdi,if=ide,index=0 \
  -netdev user,id=n0 -device e1000,netdev=n0,romfile= \
  -audiodev wav,id=snd,path=capture.wav -device AC97,audiodev=snd \
  -serial file:COM1.log -rtc base=utc -boot c
```

此例的输出写到 WAV，**不直接播放到扬声器**。按 F9 打开采样、F4 试片或 F8 打开原站，正常关机后再分析。`-audiodev wav` 的 `ac97.pi` 和 `ac97.mc` 提示来自未提供的录音输入，不代表输出通过或失败。音频与网络应分轮记录。复用文件名会覆盖日志，请每次换目录。不要在公网暴露 QEMU monitor 或转发任何端口。
