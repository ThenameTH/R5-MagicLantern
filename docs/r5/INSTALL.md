# Install and recovery

> **BootDisk must already be enabled in the camera.** This is a persistent camera setting, not a card file. No SD-card marker, `AUTOEXEC.BIN`, or card injector can make ML load while BootDisk is off. The boot-marker injector only repairs the SD card; it cannot enable BootDisk. See [BootDisk and the boot card](BOOTDISK.md).

## Requirements

- **Camera:** Canon EOS R5 (original), Canon firmware **2.2.1**.
- **Boot:** the camera's `BootDisk` flag must already be enabled. The SD card must carry the `EOS_DEVELOP` / `BOOTDISK` markers and `AUTOEXEC.BIN`. A camera-formatted card loses both the markers and the files. The included Windows [boot-marker injector](../../tools/boot_injector/README.md) can restore the markers, but **not** the camera's BootDisk setting.
- **Card:** back up the SD card before copying anything. Use a card you can recover from a computer.
- **Do not install this build on an R6, R5 Mark II, R5 C, or an R5 on another firmware version.** The addresses and binaries are specific to EOS R5 firmware 2.2.1.

## BootDisk and the boot card

The [boot flowchart](r5-boot-flowchart.png) shows the order: camera BootDisk → SD markers → `AUTOEXEC.BIN` → ML. If BootDisk is off, every card falls through to normal Canon startup.

- BootDisk is stored in the camera (BootInfo/NVRAM). It is not cleared by formatting a card.
- `EOS_DEVELOP` and `BOOTDISK` are stored in the SD card's boot area. A camera format removes them.
- `AUTOEXEC.BIN` and `ML/` are normal files at the SD card root. A camera format removes them.
- The Windows injector writes only the markers/checksums after a format. It does not enable BootDisk, and it does not copy `AUTOEXEC.BIN` or `ML/`.
- Detailed procedure, limitations and the offline test scope: [BootDisk and the boot card](BOOTDISK.md).

## Release contents

The release package uses this card layout:

```text
AUTOEXEC.BIN
ML/
  modules/R5_221.sym
  fonts/cjk.rbf
  fonts/ui24.rbf
  fonts/ui48.rbf
  data/zh_cn.bin
  LUTS/
    SHELF.TXT
    ART/01M.BIN … 27M.BIN
    ART/01T.BIN … 27T.BIN
    ATTRIBUTION.txt
    README.md
R5LUTS/                         user-supplied LUT library
```

### LUT library

The release carries the firmware and the LUT Shelf UI assets, but **not the third-party LUT blobs**. Several source LUTs have no redistribution permission, so they are intentionally outside the repository.

To use the LUT Shelf, provide a matching library under `R5LUTS/`:

```text
R5LUTS/
  ACTIVE.TXT                    two-digit selected id, for example 07
  STUDIO.JSON                   names and palettes used by LUT Studio
  BLOB/
    LUT01.BIN … LUTnn.BIN       83,036-byte UserDef1 blobs
    INDEX.TXT
    ATTRIBUTION.txt
```

The release's `ML/LUTS/SHELF.TXT` describes 27 UI items. A custom library can be shorter (up to 64 items); update `SHELF.TXT` and the `ART` files together. `R5LUTS/ACTIVE.TXT` chooses the item that the LUT Shelf highlights when it opens; it does not apply a Picture Style by itself.

### Feature pack (2026-12-30)

The feature-pack build uses the same card layout and needs no extra card assets: only `AUTOEXEC.BIN` and `ML/modules/R5_221.sym` change relative to the LUT Shelf release. It adds image-analysis overlays, Advanced Bracket exposure bracketing, Bulb Timer and focus stacking. These features are only validated within the scopes described in [Feature pack](FEATURE-PACK.md).

Revision 2 fixes focus stacking when a CFexpress card is inserted and removes diagnostic file logging: the release firmware does not create `ML/LOGS/R5DIAG.TXT`. If you installed an earlier feature-pack build, simply replace `AUTOEXEC.BIN` and `ML/modules/R5_221.sym` with the r2 files.

The later 2027-01-01 UI v3 build adds an optional runtime diagnostic logger under **ML menu → Debug → R5 诊断日志**. It is off by default; when enabled it writes `ML/LOGS/R5DIAG.TXT`. See the [UI v3 release notes](RELEASE-NOTES-2027-01-01-UI-V3-IDLE-FREEZE.md). The r2 behavior above still applies to the 2026-12-30 r2 build.

Before using them:

- **Focus stacking:** in the Canon menu open **Customize Buttons** and assign the shutter button half-press to **Metering only** (not "Metering and AF start"). ML cannot move AF off the shutter button on R5. Also use an AF lens in One-Shot AF, turn **Continuous AF** off, set **single-shot drive**, and turn HDR bracketing off.
- **Bulb Timer:** use the camera's dedicated **B/Bulb mode**, single-shot drive, and set `Bulb Timer → Exposure duration` and `Display during exposure` as described in the guide.
- **Advanced Bracket:** use **M mode** with manual ISO. Only Exposure (Tv/Ae) bracketing was tested on R5; turn the bracketing switch off when you do not want a sequence.

Some new menu entries are in English even when the Chinese UI is active (`Advanced Bracket`, `Bulb Timer`, `Focus Stacking`).

## Install

1. Power off the camera, remove the SD card and copy its contents to a computer.
2. Copy the contents of the release's `card/` folder to the card root, keeping `AUTOEXEC.BIN` and `ML/` at the card root.
3. If you already have a compatible `R5LUTS` library, copy it to the card root as well. Do not overwrite it with an empty folder. The release's `card/R5LUTS/README.md` is only a placeholder notice, not a LUT library.
4. If the card was formatted, run the [boot-marker injector](../../tools/boot_injector/README.md) to restore `EOS_DEVELOP` / `BOOTDISK`; see [BootDisk](BOOTDISK.md). If the card was already prepared before this install, this step is not needed.
5. Insert the card and power on the camera.
6. Press the **Trash** button to open the Magic Lantern menu.
7. Open **LUT → LUT 胶片库**. Browse with left/right (or the direction keys), choose a card, and press **SET** or tap the centre card to apply it.
8. Use **LUT → 恢复 Canon 标准色彩** to return to Canon Standard. The seven stock Picture Styles are unchanged.

For feature-pack usage (overlays, bracketing, bulb timer and focus stacking) see [Feature pack](FEATURE-PACK.md).

The LUT Shelf applies through **UserDef1**. Do not register a Picture Style file with EOS Utility after applying a LUT; that would overwrite `UserDef1`.

## Recovery

If the camera does not start or shows an error:

1. Power off, remove the battery and wait at least 10 seconds.
2. Remove the SD card, reinstall the battery and start the camera without the card. Confirm that Canon's normal interface returns.
3. On a computer, rename or remove `AUTOEXEC.BIN` from the card. With no `AUTOEXEC.BIN`, the camera boots normally while `BootDisk` remains enabled.
4. For a known-good card state, restore the backup made before installation.

Do not format the card as a first recovery step. `BootDisk` is a persistent camera setting, and card formatting removes the boot markers and ML files this build needs. After a format, restore `AUTOEXEC.BIN` and `ML/`, then use the [boot-marker injector](../../tools/boot_injector/README.md) to re-add the markers.
