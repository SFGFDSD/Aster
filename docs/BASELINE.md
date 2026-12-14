# 开发起点与只读运行库

开发基线是 `0.10.1`（`b62110d3a7a7a51294e644d487a93ba493d38d8a`），独立分支 `work/v0.11.0`。0.10.1 参考盘 SHA-256 `03d2d1ae11cb925832461fab7184ddf8bfa7662227a9aa4a2e3727a763ff6c43`，只用副本做对照，不拿它制盘。0.11.0 只提供新装，不把旧偏好或同名卷接入新机。

## 仅限源码构建路线 A

参考：`SFGFDSD/Aster` main，`v0.8.0` (`cd46c7601fb326d87732130593d1d2075f2c3ea9`)。原版干净压缩包 `Aster-0.8-VirtualBox.7z` SHA-256 `9faf6a15e597025acd82bcb95a5b853352d80bd7cfe63ec518d227cd57a06263`；解压出的 **未登记、未启动** `Aster.vdi` 为 `f52ea6d1031cbbbd65ebb5f333d9c94f8ecf7a00469f1fecce12b650083a7d02`。登记、克隆、写入后不可再比整盘哈希。`docs/BASE08.id` 是旧盘前 601,448 个逻辑扇区的 SHA-256。

`tools/base_runtime.py` 校验固定扇区后，仅重用规定的依赖与素材。0.8 的个人卷、旧内核、桌面程序与 VM 配置均不进入新机。可用不同机器标识重新封装同一逻辑盘，不可自行篡改 UUID 冒充参考盘。另见 [BUILD.md](BUILD.md) 的路线 B。
