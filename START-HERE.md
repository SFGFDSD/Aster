# 第一次使用 Aster 0.11.0

**[下载 Aster-0.11.0-VirtualBox.7z](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-VirtualBox.7z)**　·　[校验表](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-SHA256SUMS)　·　[离线图文手册](https://github.com/SFGFDSD/Aster/releases/download/v0.11.0/Aster-0.11.0-QuickStart.html)

只需上面的整机 7z，GitHub 自动生成的源代码 ZIP 不能启动。这是一台新机，不需要先装 Aster 旧版。

## 先留退路

旧机正常关机，检查「已关闭」，完整备份整机目录、快照和外部关联介质。不要把旧盘放进新目录，也不要把空盘接给原来的 `.vbox`。Aster 不会自动迁移旧偏好或浏览器资料。新收到的压缩包先核对附件校验表，例如：

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath '.\Aster-0.11.0-VirtualBox.7z'
```

## 开机只需要三步

1. 在 x86-64 电脑上准备 VirtualBox 7.x，确认硬件虚拟化开启。完整解压到新目录，原始压缩包留作空机备份。
2. 管理器选择 **添加**，打开可写副本中的 `Aster-0.11.0/Aster.vbox`。不是新建虚拟机，不是导入 OVA，**不是选择 VDI**。保持 VBoxVGA、单屏、BIOS、IDE 和 3D 关闭。先断开虚拟网线。
3. 启动，看到夜航桌面后先试 F3 便笺，写一个测试文件，Ctrl+S。用星标 → 关机 → 确认，等机器完全关闭。再启动，F2 检查内容。

## 下一步

- **换外观**：F6 → 外观，选想要的目标。Esc 取消，Enter 应用。只还原这一页不会动浏览器、网站授权或共享开关。
- **看本地记录**：普通 HTTP(S) 默认保存，隐私窗口临时，独立应用与普通入口分开。锁形入口和 F6 共用[网站资料](docs/SITES.md)。本地删除不删除账号和云端资料。
- **看不清或指针对不上**：先设主机缩放因子 100%，Ctrl+Alt+D 看实际像素，Ctrl+Alt+0 固定回 1280×800。[分辨率、指针、多选与共享](docs/FOLD.md)
- **回到旧机**：先正常关闭新机、备份。不要删除原盘。重新启动保留的旧机目录。新机内重要文件须另行导出；不要把个人卷按偏移拼接。[离线交换与恢复](docs/TRANSFER.md)

本版建议只在隔离副本试用。未启用 WebKit 进程沙箱。不要使用敏感信息、真实账号或唯一副本。若出现已确认资料丢失、误删、损坏或可重复的整机卡死，停止使用，保留现场与上一份可还原副本，先离线核对。

[开机卡](docs/START.txt) · [本次变化](docs/CHANGES.md) · [分项结果](docs/RESULTS.md) · [手册](docs/GUIDE.md) · [开发者校验](docs/DELIVERY.md)
