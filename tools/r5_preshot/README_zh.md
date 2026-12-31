# R5 PreShot：相机预拍摄 + 主机端选帧

版本：0.2.1  
适用：初代 Canon EOS R5（固件 2.2.1）配合 R5 Pre-Shoot 相机固件使用。

## 这是什么

相机固件负责：

1. 真实半按快门时自动开始一段合成连拍；
2. 真实全按时记录标记帧；
3. 保存整段序列，并在照片旁写成 `R5PRE_NNNN.TXT` 标记文件；
4. 如果这次半按始终没有全按，相机在写完卡后只删除**本次尝试新生成**的照片。

本工具负责：

- 读取 `R5PRE_NNNN.TXT`；
- 自动选出标记锚点前约 0.5 秒的帧，以及整个后续标记序列；
- 只复制这些帧到输出目录，并做 SHA-256 校验；
- 绝不删除、重命名或修改源文件。

旧命令 `list` 和 `pick` 继续可用，用来查看已有连拍或按手动时刻裁切。

## 运行要求

- Python 3.9 或更新版本；
- 不需要安装第三方 Python 包；
- 不需要 ExifTool，时间由工具内置的 CR3/JPG 元数据解析器读取。

相机固件、安装说明和恢复资料在配套的 `R5_PRESHOT_SUITE` 发布包中。相机端完整流程和限制见 [R5 Pre-Shoot 文档](https://github.com/ThenameTH/R5-MagicLantern/blob/main/docs/r5/PRESHOOT.md)。

## 相机端工作流

1. 启动相机并设置好参数，再在 ML 菜单的 **Shoot** 页把 `R5 Pre-shoot` 设为 `ON`。
2. 相机设为静态照片、LiveView、电子快门、H+/H 连拍；建议手动对焦或用 AF-ON，避免每半按一次都触发对焦。
3. 真实半按快门，相机开始约 20fps 的卡内连续拍摄。
4. 要保存时，至少等半按约 0.2 秒后再全按（首次验收建议等 0.4–0.6 秒）；全按事件成为标记。保持或松开全按/半按后，序列会停止。
5. 如果没有全按就松开半按，或者半按持续超过约 1.5 秒仍未全按，相机会停止并在写卡结束后删除本次尝试的照片。
6. 拍摄结束后等待相机完成写卡。成功的序列旁边会多一个 `R5PRE_NNNN.TXT`。
7. 用读卡器把照片文件夹复制到电脑，运行本工具的 `preshoot` 命令。

相机端参数（固件写死）：

- 总拍摄窗口从半按开始约 2.0 秒；
- 未全按的最长半按窗口约 1.5 秒；
- 全按后继续拍到松开全按/半按或总窗口上限；
- 电子快门、H+ 推荐；半按期间所有帧都会先写入卡；
- 本次尝试的文件号范围必须是连续的、同一个 Canon 文件夹；遇到文件夹切换或文件号回绕时不会自动删除，避免误删。

## 主机端：按相机标记选帧

以下示例假设当前目录是 `r5_preshot.py` 所在目录；在仓库中先进入 `tools/r5_preshot`，在发布包中进入 `host`。

```bash
python r5_preshot.py preshoot "/照片文件夹/DCIM/103CANON" --out "/输出文件夹"
```

`preshoot` 会在输入文件夹（默认递归）里找最新的 `R5PRE_*.TXT`。找到后：

- 以标记中的 `anchor` 文件为锚点；该锚点是全按事件附近最后完成的帧；
- 默认复制锚点前 0.5 秒内的帧，以及标记序列内锚点及其后的全部帧；
- 只考虑标记的 `start`..`end` 文件号范围，不会把相邻的旧照片或下一段连拍带进去；
- 不修改输入文件夹。

常用选项：

```bash
# 明确指定标记文件
python r5_preshot.py preshoot "/照片文件夹/DCIM/103CANON" --marker "R5PRE_0001.TXT" --out "/输出文件夹"

# 只看选择结果，不复制
python r5_preshot.py preshoot "/照片文件夹/DCIM/103CANON" --dry-run --out "/输出文件夹"

# 全按后最多保留 0.3 秒
python r5_preshot.py preshoot "/照片文件夹/DCIM/103CANON" --after 0.3 --out "/输出文件夹"

# 输出目录已有同名文件时允许覆盖（只覆盖输出目录）
python r5_preshot.py preshoot "/照片文件夹/DCIM/103CANON" --overwrite --out "/输出文件夹"
```

`--before` 默认 0.5 秒。`--after` 省略时包含该序列中锚点后的全部帧。`--no-recursive` 可只扫描给定文件夹；`--no-verify` 可跳过复制后的 SHA-256 校验。

### 标记文件格式

相机生成的标记文件是纯文本，例如：

```text
R5PRESHOT1
version=1
prefix=5A7A
start=854
anchor=862
end=868
base_shots=50074
anchor_shots=50082
end_shots=50090
```

`start`/`anchor`/`end` 是 Canon 文件名中的四位文件号。工具若找不到锚点文件会直接报错，不会悄悄改选别的帧。`base_shots`/`anchor_shots`/`end_shots` 只是诊断信息；即使这些可选字段不是数字，工具也会忽略它们，不影响按 `start`/`anchor`/`end` 选帧。

## 旧用法：手动裁切已经存在的连拍

### 查看连拍帧的拍摄时间

```bash
python r5_preshot.py list "/照片文件夹/DCIM/100CANON"
```

`list` 只读元数据，不复制文件。可加 `--json` 或 `--no-recursive`。

### 按目标时刻或文件裁切

```bash
python r5_preshot.py pick "/照片文件夹/DCIM/100CANON" \
  --anchor "2026-12-30 13:41:09.12" \
  --before 0.2 --after 0 \
  --out "/输出文件夹/selected_0.2s"
```

也可使用 `--anchor-file "C003.CR3"`，或 `--latest`。`--dry-run` 可先预览。

## 输出

输出目录保持所选帧的相对路径，并生成：

- 复制出的 CR3/JPG 文件；
- `manifest.csv`；
- `manifest.json`，其中相机标记流程会额外包含 `preshoot` 段，记录标记文件、文件号范围、锚点文件、base/anchor/end shots 等。

工具默认对每个复制文件做 SHA-256 校验；输出目录已有同名文件时默认停止，不覆盖源文件，除非指定 `--overwrite`。

## 时间与画质

- 相机本地时间取自 EXIF `DateTimeOriginal`，小数秒取自 `SubSecTimeOriginal`；
- 测试用 R5 实拍 CR3 的该字段为两位，约 10ms 分辨率；20fps 连拍帧间隔实测约 50ms；
- 电子快门 RAW 为 12-bit；机械/电子前帘 H+ 约 12fps，RAW 为 13-bit；20fps 预拍使用电子快门。

## 边界与限制

- **仍是落卡预拍**：半按期间 Canon 会把每一帧写到卡上。它不是 R5-mod 私有端口那种内存内预拍。
- 只有本次尝试**未出现全按标记**时，相机端才会删除本次新文件。删除要等相机写完卡并回到空闲，可能需要数秒到十几秒；在删除完成前不要拔卡或关机。
- 用户半按后重新按下快门会触发安全保护，相机可能保留这批文件而不是删除；这是为了防止删掉你新拍的照片。相机屏幕会给出提示。
- 文件夹切换、文件号回绕、找不到 Canon 照片文件夹、或相机空闲超时，会自动放弃删除并保留文件，同时显示提示。
- 半按模式启用后，任何半按都会开始一段预拍；请用 AF-ON 或 MF，并在不需要时关闭。
- 正式固件默认不写 `ML/R5PRESHOT.LOG` 诊断日志；`R5PRE_*.TXT` 是主机选帧必需的标记文件，会正常保留。

## 自测

在 `r5_preshot.py` 所在目录运行：

```bash
python tests/test_r5_preshot.py -v
```

15 个测试覆盖：CR3/JPG EXIF 时间、手动按时刻/文件裁切、输出冲突保护、含 `R5PRE` 标记的自动选帧、前后窗口限制、缺少锚点时的安全失败、旧版非数字诊断字段的容错。

## 文件

- `r5_preshot.py`：命令行工具
- `tests/test_r5_preshot.py`：自包含测试（使用合成 CR3/JPEG 容器）
- `README.md`：英文说明
- `README_zh.md`：本说明

相机固件、安装说明和恢复资料在配套的 `R5_PRESHOT_SUITE` 发布包中。本工具属于 R5-MagicLantern 项目，按 GNU GPL v2.0 发布，见仓库的 `COPYING`。
