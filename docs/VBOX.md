# VirtualBox 7.2.22 · 从登记到关机

**普通用户直接用 [START.txt](START.txt) 即可。** 不要把实验室的 IEM、Null 后端或 5% 虚拟时钟设置用于日常试用。下文的归档文件名相对于证据包的 `Evidence/release/`。

## 在自己的电脑上复测默认配置

1. 用 x86-64 电脑和已启用的硬件虚拟化。先完整解压；尚未登记时，可在 `Aster` 目录运行 `sha256sum -c SHA256SUMS`。如果之前已经保存过文档，先把原来的虚拟机完整备份，**不要用新盘覆盖旧盘**。
2. 添加 `Aster.vbox`，保留包内 CPU、显示和声卡配置。先断开虚拟网线，调低宿主音量。启动后按 `F6` 确认显示声卡且音量非零，再按 `F4`，等短片首帧出来后点中央播放。
3. 看三件事：用宿主秒表量从点播放到结束的时间；看**画面左下角的片内时码**是否跟着播放条变化；听左右声道的配乐，点一次“静音”再恢复。只看进度条或系统的 PCM 计数，不足以确认声画正常。没有声音时检查 VirtualBox 的“启用音频输出”、宿主音量混合器和默认输出设备。
4. 用 `F3` 写一条测试便笺，`Ctrl+S` 保存，从电源菜单正常关机。再启动用 `F2` 检查。若需要联网，关机后接回 NAT 网线，再开机用 `F6` 看地址，用 `F1` 访问 `https://example.org/`。`F8` 的站点测试另做一轮，先观察是否能自然连续播放，再记录任何手动暂停或拖动。不要登录、授权或输入敏感信息。
5. 需要诊断时，可在**关机状态**把串口 1 的模式从“断开”改为“原始文件”，选择一个新的可写文件路径。开机后在播放前按一次 `F9`，正常关机后再用源码中的 `python3 tools/analyse.py --log /path/to/COM1.log` 查看。文件可能包含网址和文件名，分享前请检查并去除隐私信息。

## 本次实测范围

本次测试环境无法使用 VT-x/AMD-V、`/dev/vboxdrv` 或物理声卡。验证分成三个问题：解压后的配置能否被 VirtualBox 识别？系统盘能否在 VirtualBox 设备模型上启动、解码本地片并给声卡提供正确音频？同一内核能否通过 VirtualBox 的 ALSA 后端把两个声道传到宿主？三项分别验证，不把独立测试拼成一场实时播放。

## 1. 分发包的实际登记

* 在另一目录解压 **`Aster-0.8-VirtualBox.7z`**。12 个文件，核验 `SHA256SUMS` 和 `Extras.sha256`。使用随包的 `tools/verify.py` 验证默认配置、VDI、固定区和文档空白状态，重新生成的 `CONTENTS.tsv` 完全匹配，再用 `qemu-img` 检查、比较。见 `archive-check.log`。
* 测试虚拟机正常关机并注销后，用 VirtualBox **7.2.22 r175245** 的 `VBoxManage registervm` 登记解压出来的 `Aster.vbox`。`showvminfo` 正确解析同一目录下的 VDI，`showmediuminfo disk` 识别为 326 MiB 的独立动态 VDI，随后只注销，不删除文件。见 `vbox/registered-from-archive.txt`、`vbox/medium-from-archive.txt`。不需要导入 OVA。
* 默认配置：1 CPU、2048 MiB、BIOS、I/O APIC、UTC、PIIX4 IDE 主通道主盘、VBoxVGA 32 MiB、3D 关、PS/2 键鼠、Intel 82540EM NAT、ICH AC97 / STAC9700，宿主音频后端 **Default**，输出开、输入关。没有调试路径和强制软件执行。仅验证了解压后的登记和介质引用；**没有在 VT-x / AMD-V 下用这组默认值启动**。

## 2. 同一系统盘的启动与 Orbit

用另一份启动前 VDI 哈希相同的副本。宿主为 x86-64 Linux，在用户态目录装载 Oracle VirtualBox 的程序、设备模块和 C API。通过 SDK 前端启动，运行时使用路径映射和 VirtualBox 自带的 IEM Recompiler，不是用 QEMU 生成 VirtualBox 的截图。受宿主限制，测试副本内存改为 **992 MiB**，COM1 接文件，声卡后端设为 **Null**，开启 AC97 控制器和音频驱动的调试记录。对照 `vbox/as-built.txt` 与 `vbox/iem.txt`。

### 真实操作顺序

1. BIOS 从硬盘启动。串口读到 `Prism 291 system objects`、IDE 主盘、1280 × 800 VBE、PS/2、AC97、E1000、DHCP 地址 `10.0.2.15`、FXSAVE、ring 3 `/system/aster`，再到 `desktop ready`。`vbox/desktop0.png` 是这一轮的桌面。DHCP 交换不等于浏览器已经访问互联网。
2. 发出 `F9`、`F4` 键，WebKitGTK 2.54.3 创建网络和页面子进程。`vbox/webkit1.png` 只有窗口和空白页，不算媒体播放。IEM 极慢，**在载入页面期间**通过调试 API 将虚拟时钟从 100% 调至 **5%**，直到录完才改回。`vbox/probe.log`、`vbox/VBox-extract.log` 保留设置和恢复记录。宿主时钟还出现过一次长跳变，不能直接用开关机 UTC 相减计算启动性能。
3. `vbox/webkit4.png` 显示放映室控件；`vbox/film-ready.png` 显示短片首帧。确认 `ready=4` 后，从 VirtualBox 的 PS/2 鼠标接口向 (640,400) 发按下与松开。没有用 JS 设置媒体时间，也没有从宿主给虚拟声卡注入配乐。播放进度由 0 到 16 秒，最后 `paused=true`、`error=0`。完成后恢复正常时钟，点右上角电源，再按回车。`vbox/menu2.png` 是确认框，`VBox-extract.log` 记有 **ACPI S5 → PoweredOff**。关机后的 `vbox/after-IEM.txt` 表明固定区未变，文档区仍为空；用过的 VDI 容器自身哈希已经不同。

| 客体诊断时间 ms | 最近一次媒体时间 s | 引擎报告总帧 / 丢帧 | 截图 | 片内烧录标记（秒 + 帧） |
| ---: | ---: | --- | --- | --- |
| 956222 | 0 | 0 / 0 | `film-ready.png` | 00 + 00 |
| 959292 | 2.49 | 2 / 3 | `film-01.png` | 00 + 01 |
| 962706 | 5.74 | 4 / 4 | `film-02.png` | 04 + 02 |
| 965704 | 8.71 | 6 / 4 | `film-03.png` | 06 + 09 |
| 968567 | 11.37 | 6 / 4 | `film-04.png` | 06 + 09 |
| 971718 | 13.67 | 7 / 4 | `film-05.png` | 08 + 06 |
| 974520 | 16.00 | 7 / 4 | `film-06.png` | 08 + 06 |
| 977508 | 16.00，暂停 | 7 / 4 | `film-07.png` | 12 + 05 |

`vbox/COM1.log` 是完整客体串口日志，`vbox/events.txt` 是观察器读取诊断并完成截图时的宿主时间（启动时重读了前两行媒体记录）。从发出鼠标点击到观察到结束，宿主记录跨约 7 分 6 秒。两者不是逐帧同步采集。`media-review.txt` 中的最相似帧编号来自逐一比较盘内视频的 288 个源帧，与图中的烧录时码一致。`vbox/rectangles.csv` 取 `[400,880) × [271,541)` 的 480 × 270 图像区。第 3、4 张及第 5、6 张区内字节分别相同。引擎早期甚至有丢帧数大于总帧数的报告，不能据此算准确帧率。**有实际画面变化，但显示严重滞后，不能称为流畅播放**。本轮没有在 VirtualBox 访问或播放 B 站。联网声画记录见 [QEMU 测试](TESTS.md)。

### 声卡一侧拿到了什么

* 客体累计提交 766,976 个双声道 PCM 帧。`vbox/VBox-extract.log` 中控制器 `Stream1` 为 48,000 Hz、每帧 4 字节、`offRead = 3067904 bytes`，与客体计数一致。VirtualBox 的 DMA 和设备流两份原始调试文件逐字节相同，保存在 `vbox/raw/`，文件名末尾附 `.bin`，见 `streams.txt`。
* 原始调试文件的 RIFF、data 长度字段是 0，两项正确的长度值被附加在尾部，不能直接用普通播放器读。`tools/check_orbit.py` 验证格式、两个尾部长度、实际字节数，只取 68 字节头与 8 字节长度尾之间的原始 PCM。**`vbox/Orbit-AC97.wav` 只重封装了容器，音频字节未改**，48 kHz S16LE 立体声，15.978667 秒。PCM SHA-256 为 `8bb4d7f853b9706654ab821a30e549a2f07cb134cdf35f1536f49a226776cc0e`。
* 以合格的分发盘为输入，另用 FFmpeg 解码盘内原片作参照。取一秒左声道找一个固定偏移（参照比采集多出开头 1024 帧），对整段 766,976 帧做归一化点积。左 0.999999986，右 0.999999985，拟合增益分别为 0.749924 和 0.749923，与系统音量 75% 一致。见 `vbox/compare.txt`。没有对设备音频分段对齐、调速、变调或以参考音轨替代采集。
* 这证明了**播放时 VirtualBox 的虚拟 AC97 控制器取得了正确配乐**。Null 不是出声的后端；本轮的 `DrvAudioPlay` 文件仅有 68 字节的头，关闭时被移除，见 `vbox/probe.log`。不能从控制器采集推断音频流实时连续、到达了宿主实体扬声器，或与画面同步。

从源码目录复核。设置两个路径指向**未启动的独立盘**和解压后的目录。需要 Python 3.11+、NumPy、FFmpeg。省略 `--save-wav` 时不输出文件。

```bash
DISK=/path/to/Aster/Aster.vdi
E=/path/to/Evidence/release
python3 tools/verify.py "$DISK" --clean --system docs/SYSTEM.id
python3 tools/check_orbit.py "$DISK" "$E/vbox/raw/ac97DMAReadSD1-0.wav.bin" --save-wav Checked.wav
cmp Checked.wav "$E/vbox/Orbit-AC97.wav"
python3 tools/analyse.py --log "$E/vbox/COM1.log" --wav Checked.wav
```

## 3. 独立的 ALSA 输出试验

**另一台测试虚拟机，不是上一节的媒体运行。** 为确认音频还能否到达宿主用户态，在完全独立的 34 MiB 临时盘中放入同一份 `kernel.bin`（SHA-256 见 `alsa-test/hashes.txt`）和一个无 libc 的 ring 3 测试程序 `tests/pcm_guest.c`。不加载桌面、浏览器、GStreamer 或影片。320 MiB、1 CPU、IEM、无网卡、正常虚拟时钟。声卡用 ICH AC97，VirtualBox 音频驱动改为 **ALSA**，Linux 的 ALSA `default` 由 `file` 插件记录，末端接 `null`，不连接实体设备。`alsa-test/alsa.conf` 是当时的测试配置，不要覆盖自己电脑的音频设置。

测试程序先发 1.2 秒左 440 / 右 660 Hz 的三角波，再发 1.2 秒左 880 / 右 550 Hz。`alsa-test/COM1.log` 显示提交成功后由程序正常关机。`VBox-extract.log` 显示初始化 ALSA、选择 default、控制器读 460,800 字节及 ACPI S5。**`alsa-test/alsa.raw` 是宿主 ALSA 插件实际收到的 115,200 个双声道帧**，与控制器 DMA、设备流和 `DrvAudioPlay` 的有效 PCM 逐字节相同。SHA-256 `6e8aafc2da84ef26fc104c17f91f4a33fb68ebfbfff1ae3a8629f21e2621f281`。两段各做一次 FFT，左右四个峰都吻合。`alsa-test/ALSA.wav` 是加上普通 WAV 头的副本，`results.txt` 为测量值。另由 `tests/evidence.py` 独立计算三角波，并按 C 的规则模拟测试程序和内核 75% 音量的两次整数截断。与实收的 230,400 个声道样本逐个比较，差异数为 **0**，见 `media-review.txt`。

开发者若想生成这块**无桌面、播放测试音后自动关机**的临时盘，可在构建过内核后执行（不改分发盘）：

```bash
D=$(mktemp -d /var/tmp/aster-tone.XXXXXXXX)
mkdir -p "$D/root/system"
cp "$WORK/kernel.bin" "$D/"
gcc -Os -Wall -nostdlib -ffreestanding -fno-stack-protector -static -o "$D/root/system/aster" tests/pcm_guest.c
python3 tools/disk.py "$D"
qemu-img convert -f raw -O vdi "$D/aster.raw" "$D/AudioCheck.vdi"
python3 tools/vm.py "$D/AudioCheck.vdi" "$D/AudioCheck.vbox"
```

该命令只生成普通测试盘和默认配置，不复现软件仿真与宿主文件采集环境。实际机器若要听音请先调低音量。复核归档的宿主录音可直接用 NumPy：

```bash
python3 - "$E/alsa-test/alsa.raw" <<'PY'
import sys, numpy as np
x = np.fromfile(sys.argv[1], '<i2').reshape(2, 57600, 2)
print(np.abs(np.fft.rfft(x, axis=1)).argmax(axis=1) * 48000 / 57600)
PY
```

两次试验证明的是不同环节，不能宣称已在一台正常加速的 VirtualBox 电脑上流畅、有声地观看网络影片。
