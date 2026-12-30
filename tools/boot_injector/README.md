# EOS R5 ML 引导注入器（Windows GUI）

用于初代 Canon EOS R5（固件 2.2.1）的 SD 卡在相机格式化后，重新写入
`EOS_DEVELOP` / `BOOTDISK` 引导标记。带界面，自动备份、锁定卷、回读校验。

**只写引导标记，不写分区表，不复制/删除照片、R5LUTS 或 ML 文件。**

**下载：** [R5_ML_BootInjector-v1.0.0.exe](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5.221-feature-pack-20261230-r2/R5_ML_BootInjector-v1.0.0.exe)  
**前提：** 相机必须先开启 `BootDisk`。这是机身持久设置；本工具**不能**开启
BootDisk，只能修复 SD 卡的引导标记。详见
[BootDisk 与启动卡](../../docs/r5/BOOTDISK.md)。

## 交付文件

- `R5_ML_BootInjector-v1.0.0.exe` — 最终 GUI 程序（GitHub Release 附件），已内嵌
  `requireAdministrator` 清单（启动时 Windows 会弹 UAC）。本地构建输出为
  `dist/R5_ML_BootInjector.exe`。
- 源码：`r5bootflags.py`、`winraw.py`、`r5_boot_injector.py`
- 测试：`test_bootflags.py`
- 图标：`assets.ico`
- `build.ps1`：重建命令

当前构建：`R5_ML_BootInjector.exe`，11,081,028 字节，SHA-256
`CF8114AE64D4E97F3497A2C0EAFE5055BD5961C3C72A7C85D83DE629FC5381C5`。

## 使用前

1. **相机必须先开启 BootDisk**。此前安装过 ML 并成功启动过，就说明已经开启。
   这个设置保存在相机里，格式化卡不会清除它；但本工具**不能**替相机开启
   BootDisk。
2. 目标卡必须是 **初代 R5 2.2.1 使用的卡**：Mbr 单分区、512 字节扇区、
   FAT32 或 exFAT。请用相机格式化，不要用 Windows 的格式化代替。
3. 相机格式化后，卡上还需要有：
   - 根目录的 `AUTOEXEC.BIN`
   - `ML/` 目录（包括 `ML/modules/R5_221.sym` 等）
   
   本工具只修复引导标记，**不会复制固件文件**。请从正式发布包把 `card/`
   里的 `AUTOEXEC.BIN` 和 `ML/` 复制到卡根目录。
4. 关闭资源管理器、图片查看器、杀毒扫描等可能占用卡的窗口。

## 使用步骤

1. 把卡插入读卡器，运行 `R5_ML_BootInjector.exe`，在 UAC 提示中允许管理员权限。
2. 在列表中选择目标可移动卡（核对盘符、容量、型号、设备号）。
3. 点击 **注入引导标记**，确认提示。
4. 工具会：
   - 校验 MBR 分区表、引导扇区、exFAT 校验和；
   - 锁定并临时卸载卷；
   - 把 MBR 和 24 扇区引导区备份到
     `%LOCALAPPDATA%\R5BootInjector\backups\时间-操作-diskN-型号\`；
   - 只写必要的扇区：
     - FAT32：主引导扇区（扇区 0）的 `EOS_DEVELOP` / `BOOTDISK`
     - exFAT：主、备引导区标记扇区（扇区 0、12）和校验和扇区（扇区 11、23）
   - 刷新、回读并逐扇区/整体校验。
5. 成功后**拔出 SD 卡，再重新插入读卡器或相机**（Windows 在写入时卸载过该卷）。
6. 卡插回相机开机，应重新引导 ML。

如果卡上已经有合规的引导标记，工具会提示“无需写入”。

## 安全设计与拒绝条件

- 只列出 `MediaType = Removable Media` 或 `SD` / `MMC` 接口的卡；不列固定硬盘，
  也不把 USB 移动硬盘列入（脚本过滤 `MediaType=Removable Media`，排除普通 USB 硬盘）。
- 只接受 **单分区 MBR**、FAT32/exFAT、512 字节逻辑扇区。
- 写入前要求 MBR 分区起点/大小、Windows 报告、引导扇区内部字段一致。
- 拒绝 GPT、多分区、无分区表（superfloppy）、FAT16/FAT12/NTFS、4K 扇区。
- 先验证、后锁定；写入前再次读取，磁盘/卷句柄读到的引导区不一致就中止。
- 写入前必须成功保存备份；备份保存失败则不写。
- 写入后强制刷新并回读验证；验证失败会明确报错并保留备份。
- 备份目录中有 `mbr.before.bin`、`bootarea.before.bin`、`bootarea.after.bin`、
  `manifest.json`（含 SHA-256）。
- **清除引导标记**是可选操作：清除 `EOS_DEVELOP` / `BOOTDISK` 并重新计算
  exFAT 校验和；不会删除照片。清除后卡启动 Canon 原厂固件。
- 本工具不生成/修改相机内 BootDisk 标志，也不支持 R5 Mark II、R5 C、R6、
  R6 Mark II 等机型。

## 测试边界

已通过的离线测试（`python test_bootflags.py`，9 项）：

- 真实 128 GB 相机 exFAT 备份（`backups/new-128gb-before-prepare-20261227`）：
  对 `bootarea.before.bin` 的注入结果与已有
  `bootarea.after.bin` **逐字节一致**（SHA-256 也匹配）；分区起点、卷序列号、
  校验和保持一致；注入后再清除可逐字节回到注入前。
- 真实 32 GB FAT32 引导区备份：FAT32 分区表/引导扇区校验通过，注入后只改
  主引导扇区，标记和校验通过；清除后标记消失。
- MBR 拒绝测试：GPT、多分区、分区越界。
- `RawHandle`（ctypes Win32 `CreateFileW` / `ReadFile` / `WriteFile` /
  `FlushFileBuffers`）在临时文件上的读写/刷新测试通过。

> 测试用的 128 GB / 32 GB 引导区备份是本地测试素材，**不在本仓库中**。
> 在没有这些素材的机器上，`test_bootflags.py` 会跳过依赖备份的检查；
> 如需完整测试，设置环境变量 `R5_BOOT_TEST_BACKUPS` 指向含有
> `new-128gb-before-prepare-20261227/` 和 `32gb-card-original-bootarea.bin`
> 的目录。`RawHandle` 文件测试始终会运行。

**尚未在本机真实 SD 卡上执行写测试**：当前环境没有以管理员身份的自动化会话，
读卡器里也没有卡。写入路径使用与现有已验证的 R5 引导修复脚本相同的机制：
打开卷句柄 -> `FSCTL_LOCK_VOLUME` -> `FSCTL_DISMOUNT_VOLUME` -> 写 -> 刷新
-> 回读 -> 解锁。第一次正式使用前建议先用一张**可格掉的测试卡**验证，或
至少确认备份目录生成且 SHA-256 正确。你的卡上的 `BootDisk` 标志不因此改变。

## 从源码重建

需要 Python 3.11、tkinter、PyInstaller 6.x：

```powershell
cd r5-rom-export\tools\boot_injector
.\build.ps1
```

或者：

```powershell
pyinstaller --noconfirm --clean --onefile --windowed --uac-admin `
  --name R5_ML_BootInjector --icon assets.ico `
  --version-file version_info.txt --add-data "assets.ico;." `
  r5_boot_injector.py
```

## 限制与提示

- exFAT 的 `BOOTDISK` / `EOS_DEVELOP` 会覆盖引导区的 BootCode/VolumeLabel
  字段；这是 R5 引导标记本身的设计。原字节在备份中保留。
- exFAT 主/备引导区的 VolumeFlags、PercentInUse 属于正常挂载会改变的动态字段，
  本工具只改标记扇区和校验扇区，不碰 FAT、根目录和照片。
- 如果 Windows 无法锁定卷（Explorer 仍打开），请关闭占用程序、拔插卡后重试。
- 本程序未做代码签名，SmartScreen 或杀毒软件可能提示“未知发布者/磁盘写入”；
  这是自用工具，请自行核对 SHA-256。
