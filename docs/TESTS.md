# Aster 0.8 · 实测记录

**结论：可以启动和试用，不能承诺稳定看在线视频。** 从裸机引导、文档保存到浏览器和声卡输出都做过实测，但各项证据来自不同环境。下面所有文件名相对于 `Aster-0.8-Evidence.7z` 解压后的 `Evidence/release/`。截图均来自虚拟显示设备；离线查看器为便于阅读另做了压缩。项目没有把录音、测试截屏或 B 站影片写进系统盘。

## 1. 如何确认是同一份系统

本次候选的内部标记为 `r8`。分发的是**从未交给虚拟机写入**的基础盘。测试使用散列相同的副本；持久化测试复用已经提交过的那份副本。不要把用过的 VDI 的整文件哈希和未启动的 VDI 比较。

| 项目 | 数值 |
| --- | --- |
| VDI 文件长度 / 逻辑容量 | 308,283,392 字节 / 326 MiB |
| VDI SHA-256 | `f52ea6d1031cbbbd65ebb5f333d9c94f8ecf7a00469f1fecce12b650083a7d02` |
| VDI UUID | `62327ef4-92ac-4a89-b2a3-a1c4f9dc8e17` |
| 引导、内核和系统区的逻辑扇区 | `[0, 601448)`，每扇区 512 字节 |
| 固定区 SHA-256 | `73696d7e3f76bb203c2327407942a72bab7e01fa6c00b425ec417dd1217fb89e` |
| 只读目录 | 291 项，含 261 个文件；检查时读到 148 个 CA 证书 |

* `build.log`、`SHA256SUMS`、`binaries.sha256`：本次构建和部分中间产物。内核二进制 155,788 字节。Mesa 使用先前独立编译的 softpipe 子树。`qemu-img compare` 核对 raw 和 VDI 的逻辑字节，`qemu-img check` 检查容器。构建后补入固定区指纹检查，并对原始盘和写入后的副本重验，见 `system-check.log`。
* `re-image.log`：在新输出目录用同一份 `kernel.bin` 和同一暂存树重跑 `image` 阶段。两份 raw 逐字节相同，重建的 VDI / VM 使用新 UUID。**不是**在另一台空白机器从全部源代码重新构建。
* `recompile.log`：在另一目录解压测试版源码 ZIP，编译内核与桌面。换目录会改变 lwIP 断言内嵌的路径，默认内核比较未通过。用 GCC 的 `-fmacro-prefix-map` 映射这段路径后，`kernel.bin` 逐字节一致，桌面和声音插件各自的 `.text` 也一致。见 [构建说明](BUILD.md)。`source-check.txt` 确认最终 ZIP 中的编译输入与上述测试版相同。
* `archive-check.log`：从交付压缩包实际解压后，在注册虚拟机之前复核整文件 SHA-256、空白文档区、UUID、固定区和目录，再和 raw 比较。`docs/CONTENTS.tsv` 中的哈希是文件内容，不是名字或路径的哈希。

## 2. VirtualBox 7.2.22

**分发配置没有强制 IEM、调慢时钟或设置静音。** 本机没有可用的 VT-x/AMD-V 或 `/dev/vboxdrv`。以下是两次独立的 IEM 软件仿真，不能拼成一次普通硬件加速下的端到端播放。详见 [VirtualBox 逐项记录、普通主机的复测步骤和限制](VBOX.md)。

* `vbox/`：同一分发盘的副本从 BIOS 进入中文桌面，经 E1000 获得 DHCP 地址。打开本地放映室，点击播放，最后用电源菜单关机，宿主日志记录 ACPI S5。播放时虚拟时钟调至 5%。在约 7 分钟的观察期间，网页进度从 0 到 16 秒，末次报告 7 帧、丢帧 4。末张 `film-07.png` 中的短片还显示 `00:12 + 05`，未同步到结束。VirtualBox 的 AC97 设备读出 3,067,904 字节，与盘内原片解码后按一个固定偏移比对，**全部 766,976 个双声道帧**纳入比较，两声道归一化点积均大于 0.99999998。`Orbit-AC97.wav` 可直接听。宿主音频驱动为 Null，录音来自控制器，不是喇叭。
* `alsa-test/`：用同一内核和另外编译的 `tests/pcm_guest.c` 制作了一块无桌面的临时盘。用正常时钟通过 VirtualBox 的 ALSA 驱动将左右两路测试音传到宿主 `file` 插件。`ALSA.wav` 与 `alsa.raw` 的 115,200 个立体声帧与程序和内核音量计算出的波形逐样本相同。没有连接物理声卡，也没有用此盘上网。

## 3. QEMU · 桌面和冷启动

QEMU 10.0.13、TCG、SeaBIOS、1 个 vCPU、IDE 主盘、标准 VGA、PS/2、E1000 用户态 NAT 和 AC97。宿主是约 2 GiB 内存的受限环境，没有 KVM。第一轮用 Haswell-v4 和 1060 MiB；第二轮用另一 CPU 配置 Nehalem + RDRAND、2048 MiB，按需分配内存。串口分别出现 `XSAVE x87/SSE/AVX` 和 `FXSAVE x87/SSE`。

| 操作 | 证据和结果 |
| --- | --- |
| `F3` 建文档，`Ctrl+S` | `QEMU.log`：代 1，`First.txt`，24 字节。 |
| `Ctrl+B` 输入并推进任务 | `board2.png`、`QEMU.log`：代 2–4，`.Board.json` 68 字节。 |
| `Ctrl+T`、`Ctrl+L` 输入 HTTPS 地址，`Ctrl+D` | `https4.png`：两个标签，`https://example.org/` 正文和锁图标可见；代 5 新增 `Bookmark.url`。不等于验证了所有 TLS 场景。 |
| `F6` 75% 调到 60% | `volume.png`、`QEMU-banks.txt`：代 6 新增 `.volume`。最新 4 个文件共 114 字节，上一代 3 个文件共 112 字节。 |
| 关机，再从同一测试盘启动，不用虚拟机快照 | `cold.log` 恢复代 6。`c-status.png` 为便笺和音量，`c-board.png` 为任务，`c-home.png` 为起始页，`c-https.png` 为重新载入的书签正文。 |

## 4. QEMU · 本地视频与音频

放映室播放的是本机 `tools/orbit.py` 生成的 **Orbit**，不是网络视频。源文件 16 秒，480 × 270，18 fps，H.264 Constrained Baseline，288 个源帧，AAC-LC 48 kHz 双声道。WebKitGTK 使用 GStreamer，`astersink` 输出到 Aster 的 `AS_AUDIO` 系统调用，内核送给虚拟 AC97。客体输入格式 48 kHz S16LE 立体声，**QEMU 在设备另一侧写出的是 44.1 kHz WAV**，两侧计数不同是正常的。

| 首次播放的媒体时间（秒） | 0.95 | 3.90 | 6.94 | 9.99 | 13.01 | 16.00 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| WebKit 报告的总帧数 | 12 | 54 | 93 | 137 | 179 | 224 |
| WebKit 报告的丢帧 | 0 | 0 | 0 | 0 | 0 | 0 |

`QEMU.log`、`film3.png`、`play1.png` 至 `play5.png`、`large.png`。首次到达结尾时，采到 766,976 个客体 PCM 帧。另测了静音重播、暂停、定位至 11.9 秒、放大还原、解除静音后继续到结尾。整轮最高采样为 1,042,625 个客体 PCM 帧。`getVideoPlaybackQuality()` 是引擎报告，不是显存逐帧计数；**224/0 不能解释成 288 帧全部显示**。

* `Orbit-AC97.flac`：完整的本地播放虚拟声卡录音，包括操作间的静音和第二次部分播放，不是直接从源 MP4 提取的音轨。解码为原始 PCM 后与 WAV 的 PCM 哈希相等，命令和哈希见 `Orbit-pcm.txt`。整段 92.508 秒，至少一侧非零的帧折合 20.051 秒，不连续。`activity.csv` 和 `QEMU-stats.txt` 给出统计。
* **独立离线回归** `offline/`：无网卡，Nehalem，768 MiB，宿主同时在运行其他重任务。`tests/desktop.py --media` 自动点击播放并等到 16 秒结束，报告 65 帧和 17 个丢帧；PCM 仍为 766,976 帧，WAV 非静音帧折合 15.977 秒。`offline/write.log`、`offline/stats.txt`、`offline/orbit.png`、`offline/ended.png`。这组数值说明性能差异，不是同一次播放的第二种计法。

## 5. QEMU · B 站原网页

**可打开，实测有不同视频画面和音频输出；连续同步观看未通过。** 使用单独的干净副本，Nehalem + RDRAND、2048 MiB。`F8` 导航到 `https://www.bilibili.com/zh-Hans/video/BV1xx411c79H/`。没有预存影片、解析直链、代换站点或自制播放器。手动使用网页自身的播放条。`Ctrl+M` 仅给视频元素加上 `object-fit: scale-down` 样式。`F9` 对当前页面的 `video` 元素只读采样；实现见 `apps/web.c` 的 `probe`。

1. `bili/web.log`：主导航 `commit` 约 13.9 秒、`finished` 约 110.9 秒（本轮虚拟机开机后的客体时间）。播放器报告 480 × 360、时长 220 秒。点击后播放位置先到 0.233 秒和 0.733 秒附近，出现停滞。等待、暂停/恢复并手动点到约 5.47 秒后有进展。播放位置曾到达 49.318 秒。
2. **图像也必须检查。** `bili/b31.png` 到 `b32.png` 视频内部亮度平均绝对差 157.27（0–255）。`b32` 至 `b36` 五次取样中，同一区域 RGB 哈希完全相同，而关联的媒体位置从 30.56 增到 48.25 秒；`b37` 已暂停。只看进度、弹幕或 PCM 会漏掉这次停帧。
3. 手动点到 51.93 秒附近后，`b42`、`b44`、`b45`、`b46`、`b47`、`b48`、`b49` 视频区域再次明显变化，但仍出现缓冲、定位与计数重置。`b42` 的前一次页面采样仍为暂停，`b44` 到 `b48` 对应的采样均为 `paused=false`、`seeking=true`。`b49` 只有图像差记录，未配对到页面采样。末次日志停在 52.425 秒，`paused=true`、`seeking=true`，报告总帧数 5、丢帧 3。**不能把末次时间说成连续播放时长，也不能把计数直接跨段相加。**
4. 声卡侧 `bili/measurements.txt` 和 `bili/activity.csv`：44.1 kHz、16 位、双声道 WAV，共 6,767,619 帧（153.461 秒），2,881,874 帧左右值不同。任意一侧非零 2,889,597 帧，折合 **65.524 秒分散的非静音输出**，包括操作和缓冲前后片段。逐秒分桶中连续 38 桶全零，期间也有手动暂停。客体最高采样 3,148,509 PCM 帧。没有据此推断音画对齐、真实扬声器或稳定帧率。证据包只附站点测试的日志、数值、哈希和静态截屏，不分发该站视频和录音。

`bili/views.txt` 标出部分截图的宿主 UTC 和截图前最近一次 COM1 采样，**不是逐帧同步时码**。`bili/rectangles.csv` 使用 1280 × 800 屏幕上的 `[318,635) × [424,545)`，对 RGB 字节做 SHA-256，对灰度做平均绝对差。对比范围只代表该矩形，且离散样本不能排除间隙里发生过变化。B 站地区策略、登录限制、网络和页面内容都可能变化。

## 6. 文件完整性和损坏测试

| 测试 | 结果与证据 |
| --- | --- |
| `tests/prism.py` | `prism-regression.log`：同一内核，单独的最小 ring 3 测试程序。代 1 满 96 项，占满按页分配空间，实际数据 16,719,873 字节；代 2 同样 96 项，数据 4098 字节。分别翻转新一代的正文末字节、目录项、头校验的一位，或清空新头模拟未发布，冷启均读回代 1。旧格式 v0 可读代 2。 |
| `tests/desktop.py` | `offline/smoke.log`、`cold.png`、`payload.png`、`header.png`（均在 `offline/` 下）：第一次保存 5 字节，第二次再加 6 字节；正常冷启见 `one.txt` 和 `two.txt`，分别损坏第二代正文或头后仅见 `one.txt`。原始 VDI 哈希不变。 |
| `tests/export.py` | `export-regression.log`：用真实的代 6 / 代 5 测试副本。正常导出 4 个文件，拒绝覆盖已有目录。新一代正文损坏，返回 2 并导出代 5 的 3 个文件，逐字节和哈希均相符。再损坏另一代头，返回 1 且不生成残缺目录。 |

具体命令见 [构建与回归](BUILD.md) 和 [PrismFS 恢复](PRISM.md)。测试不能涵盖真实断电期间的全部可能写入顺序，不能代替备份。

## 7. 证据包说明

只按 `Evidence/release/` 判断本次分发。`legacy/`、`media/`、`rc/` 是开发历史，盘布局、内核、引擎或本地页可能不同。旧版的 VirtualBox HTTP 网页、早期 B 站播放位置和性能对照不计入本版结果。`QEMU.err`、`bili/web.err` 等保留音频输入、CPU 特性等提示，不能用进程退出码或某一行日志代替画面和声卡检查。

为缩小下载体积，打包时把截屏无损重编码为 PNG 后一起压缩。每张都核对 RGB 字节、宽和高。`Evidence/Pixels.tsv` 记录 RGB 和重编码前文件的哈希；`Evidence/Checksums.txt` 对应解压后的各个文件。在解压后的 `Evidence` 目录可运行 `sha256sum -c Checksums.txt`。

### 在本机离线复核

从解压后的**源码根目录**运行，不需要管理员权限、网络或运行中的虚拟机。先检查外层下载文件的 `SHA256SUMS`。只对可信文件运行。Python 3.11+、NumPy 和 Pillow 是基础依赖；`--vdi` 还需要 FFmpeg。

```bash
E=/path/to/Evidence
# 核对所有列出的文件与像素、两次 VBox 音频、两组图像取样和 B 站活动统计
python3 tests/evidence.py "$E"
# 重做上面的检查，并从未启动过的正式盘解码参考帧、配乐，另复核 QEMU 本地录音
python3 tests/evidence.py "$E" --vdi /path/to/Aster/Aster.vdi
```

`media-review.txt` 是媒体部分的输出。对每张本地放映室截图的 480 × 270 视频区，遍历原片 **288 帧**找平均绝对灰度差最小的帧，另报第二名的误差。图像经过色彩转换，部分还有指针或播放按钮覆盖，**不是逐像素相同**。从 0 开始的帧号与画面上烧录的时码相符：

| 测试 | 截图顺序 | 最接近的源帧编号 |
| --- | --- | --- |
| VirtualBox IEM | `film-ready`，`film-01` 到 `film-07` | 0、1、74、117、117、150、150、221 |
| QEMU Haswell | `film3`，`play1` 到 `play5` | 0、67、120、162、207、235 |
| QEMU 离线回归 | `offline/orbit`、`offline/ended` | 33、287 |

这些是稀疏取样，不代表中间各帧都被显示。对 B 站没有下载源片来比对；脚本只根据归档的截图、串口事件和逐秒 CSV 核对，不把 CSV 当作可重放的音频。`tools/analyse.py --log ... --images ...` 的图像比较区域固定为前述 B 站矩形。
