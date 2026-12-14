# Aster 0.10.1 · 折芒

**这是 0.10.0 的小修复版。** 恢复集成鼠标下的白边黑箭头；共享文字的开启与关闭会随同一台机器保留。不会把宿主权限改成双向，也不把文字保存进偏好。

- 开机用 `Aster-0.10.1-VirtualBox.7z`，不是源码压缩包。备份旧机，完整解到新目录，添加 `Aster-0.10.1/Aster.vbox`。见 [START.txt](docs/START.txt)。
- [从用过的 0.10.0 另建新机](docs/TRANSFER.md#from100) · [从 dev.2 迁移](docs/TRANSFER.md#dev2) · [磁盘布局](docs/PRISM.md)
- [拖窗、指针、互贴和网页多选](docs/FOLD.md) · [VirtualBox 核对](docs/VBOX.md) · [桌面指南](docs/GUIDE.md)
- [实测与局限](docs/RESULTS.md) · [复测方法](docs/TESTS.md) · [构建](docs/BUILD.md) · [交接与核验](docs/DELIVERY.md) · [许可与对应源码](third-party/README.md)

开发预览。WebKit 进程沙箱未启用。先断网试验，不登录、不存放敏感数据。文字共享默认关，开启前清理主机剪贴板，关机不再撤销授权。停用请点「关闭共享」，并按需在 VirtualBox 禁用。
