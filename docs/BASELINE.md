# 开发起点与只读运行库

开发基线是 [0.11.0](https://github.com/SFGFDSD/Aster/tree/bc8d672ee26b7ec698be683513cac8495b0678e7)，独立工作分支 `work/0.12.0-dev.1`。只提供独立新装，不接入任何旧的个人卷，保留旧机与原安装包。对照盘为全新 VDI，SHA-256 `d1222b0ccc8724d2127bae1fe4fde42c8029ede68f6a7e379b950442977cd77e`。紧凑重建试验只把这个精确文件当作只读来源。本批处于停交状态，未交付重建包，旧实验结果不适用于当前参考盘。这不是编译所需的输入，也不是迁移。

## 仅限源码构建路线 A

参考：`SFGFDSD/Aster` main，`v0.8.0` (`cd46c7601fb326d87732130593d1d2075f2c3ea9`)。原版干净压缩包 `Aster-0.8-VirtualBox.7z` SHA-256 `9faf6a15e597025acd82bcb95a5b853352d80bd7cfe63ec518d227cd57a06263`；解压出的 **未登记、未启动** `Aster.vdi` 为 `f52ea6d1031cbbbd65ebb5f333d9c94f8ecf7a00469f1fecce12b650083a7d02`。登记、克隆、写入后不可再比整盘哈希。`docs/BASE08.id` 是旧盘前 601,448 个逻辑扇区的 SHA-256。

`tools/base_runtime.py` 校验固定扇区后，仅重用规定的依赖与素材。0.8 的个人卷、旧内核、桌面程序与 VM 配置均不进入新机。可用不同机器标识重新封装同一逻辑盘，不可自行篡改 UUID 冒充参考盘。另见 [BUILD.md](BUILD.md) 的路线 B。
