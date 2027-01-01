# Magic Lantern for Canon EOS R5 · Firmware 2.2.1

Experimental Magic Lantern build for the original **Canon EOS R5** on **firmware 2.2.1**. It is based on Magic Lantern and the EOS R6 port by simoneluconi; the R5.221 platform adds the LUT Shelf, a touch-friendly Chinese menu UI, and the 2026-12-30 feature pack (image-analysis overlays, exposure/HDR bracketing, Bulb Timer and focus stacking). The 2026-12-31 pre-shoot addition is a card-based R5 Pre-Shoot workflow with a host-side frame selector.

> **Revision 2 (2026-12-30):** fixes focus stacking when a CFexpress card is inserted (previous r1 could report Err70 or freeze before the first frame), removes the diagnostic log file (`R5DIAG.TXT`) and removes the `R5 Focus Step Test` development menu. See [Release notes r2](docs/r5/RELEASE-NOTES-2026-12-30-r2.md).

> **UI release v2 (2026-12-31):** adds the Obsidian Amber (A) menu theme and matching LUT Shelf, plus automatic power-on restore of the active LUT. User-tested on an R5 running 2.2.1. See [UI release notes](docs/r5/RELEASE-NOTES-2026-12-31-UI-OBSIDIAN.md) and [downloads](https://github.com/ThenameTH/R5-MagicLantern/releases/tag/r5-ui-obsidian-a-20261231-v2).

> **UI release v3 (2027-01-01):** fixes the idle/display-switch freeze by moving ML's Ximr refresh into Canon's CtrlSrv, and adds an optional diagnostic log switch (off by default) under **Debug → R5 诊断日志**. User-tested on an R5 running 2.2.1. See [UI v3 release notes](docs/r5/RELEASE-NOTES-2027-01-01-UI-V3-IDLE-FREEZE.md) and [downloads](https://github.com/ThenameTH/R5-MagicLantern/releases/tag/r5-ui-obsidian-a-20270101-v3).

> Unofficial and experimental. Not affiliated with Canon. Use only on an original EOS R5 running firmware 2.2.1. This software can hang the camera or trigger an error; keep a recovery card and back up your data.

> **BootDisk is mandatory.** The camera's persistent **BootDisk** setting must already be enabled before this build can start. SD-card markers (`EOS_DEVELOP` / `BOOTDISK`) and `AUTOEXEC.BIN` cannot bypass a disabled BootDisk. The card-marker injector only repairs the SD card; it does not enable BootDisk. See [BootDisk and the boot card](docs/r5/BOOTDISK.md) and the [boot flowchart](docs/r5/r5-boot-flowchart.png).

## Status

- **Target:** original EOS R5, Canon firmware **2.2.1 only**.
- **Camera validation:** the LUT Shelf path and the 2026-12-30 feature pack were tested on an R5 2.2.1 within the scopes documented in [Feature pack](docs/r5/FEATURE-PACK.md). The Obsidian Amber UI v2 was user-tested on an R5 2.2.1 on 2026-12-31. UI v3 was user-tested on 2027-01-01 for ML menu rendering, Ximr refreshes and two automatic display-off/wake cycles, as detailed in the [UI v3 release notes](docs/r5/RELEASE-NOTES-2027-01-01-UI-V3-IDLE-FREEZE.md). The broader build is experimental.
- **Scope:** main firmware for R5.221. R6-only high-level features are disabled, and optional modules are not part of this build.
- **Not included:** Canon firmware/ROM dumps, BootDisk enable/disable tools for the camera, or third-party LUT blobs. The separate boot-marker injector only repairs the SD-card markers.

## Features

### Feature pack (2026-12-30)

Four hardware-tested feature groups are included on top of the base R5.221 build. Each is validated only in the scope listed here; see the [Feature pack guide](docs/r5/FEATURE-PACK.md) for menu paths, exact settings and limitations.

- **Image-analysis overlays** — Zebras (with custom thresholds), Spotmeter, False Color, Waveform and Vectorscope over LiveView in **LCD photo 3:2** mode. EVF, movie, HDMI, RAW and playback geometry are not validated.
- **Advanced Bracket (exposure/HDR)** — Exposure (Tv/Ae) bracketing in **M mode** using R5-native 2-byte shutter writes; 2 frames at 1 EV spacing tested with matching readback. ISO/aperture/AE/DOF/flash/Bulb bracketing remain out of scope.
- **Bulb Timer** — dedicated **B/Bulb mode**, manual entry, single-shot drive; 3 s exposure tested. Automatic B-mode entry, M+B and timing calibration are not implemented.
- **Focus stacking** — 3-frame LCD-photo stack tested (lens focus distance 79 → 85 → 92 cm), both without a CF card and with a CFexpress card inserted (recording to SD in the CF test). Requires an AF lens in One-Shot AF, Continuous AF off, single-shot drive, HDR off, and **shutter half-press reassigned to "Metering only"** in Canon's Customize Buttons. See the [Feature pack guide](docs/r5/FEATURE-PACK.md) for the exact menu settings. Automatic restoration to the starting focus is approximate.

The `R5 Focus Step Test` development menu from earlier builds is not included.

### R5 Pre-Shoot (2026-12-31, v0.4.4)

Card-based pre-shoot for the original R5. With **Shoot → R5 Pre-shoot** enabled, a real half-press starts a synthetic continuous burst, a real full-press marks and keeps the sequence, and an attempt with no full press asks Canon's FileMgr to delete only its own new still images. Every frame is written to the card first; this is **not** in-memory pre-capture.

- Hardware-tested in v0.4.3: a pure half-press removed its 6 own frames through `FM_RemoveFile` and playback cleared without a reboot; a real full-press was caught by the physical SW2 callback hook and saved with `R5PRE_0006.TXT`. v0.4.4 only disables diagnostic logging.
- v0.4.4 writes no `ML/R5PRESHOT.LOG`; the `R5PRE_NNNN.TXT` markers remain.
- The host selector in `tools/r5_preshot` keeps about 0.5 s before the anchor plus all marked frames from the anchor onward, and never changes source files. Its 15 tests pass.
- See the [Pre-Shoot guide](docs/r5/PRESHOOT.md) for camera settings, install, limits and release artifacts.

### Base build features

- **LUT tab** in the Magic Lantern menu:
  - **LUT 胶片库** — full-screen card browser with touch and button navigation, category shelves, and film-canister art.
  - **恢复 Canon 标准色彩** — leave the custom LUT and return to Canon Standard.
  - Applies through Canon's **UserDef1** custom Picture Style slot. Built-in Picture Styles are not overwritten.
- **Automatic restore** — the active LUT is re-applied after power-on using `R5LUTS/ACTIVE.TXT`; choosing **恢复 Canon 标准色彩** clears the saved selection.
- **Menu UI:** Obsidian Amber (A) theme (warm graphite chrome, amber accents, larger touch rows and an ON/OFF switch on action rows), Chinese localization and touch navigation.
- **Optional diagnostic logging (off by default):** **Debug → R5 诊断日志** (config key `r5diag.log`). When enabled it appends `ML/LOGS/R5DIAG.TXT` and, after an 8-second GUI stall, writes a `ML/LOGS/FREEZEnn.LOG` dump. With the switch off, no diagnostic logging I/O is performed. See the [UI v3 release notes](docs/r5/RELEASE-NOTES-2027-01-01-UI-V3-IDLE-FREEZE.md).
- **R5.221 platform port** using R5-specific function addresses and boot/menu data paths.

The LUT Shelf reads the user's own `R5LUTS` library. See [LUT Shelf](docs/r5/LUT-SHELF.md) for the card layout and limits.

## BootDisk is mandatory

**BootDisk is a setting in the camera, not a file on the card.** It must have been enabled once on the camera (a card that has already booted ML means it is on). No SD-card marker, `AUTOEXEC.BIN`, or card injector can make ML load while BootDisk is off.

- The Windows helper [R5_ML_BootInjector-v1.0.0.exe](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5.221-feature-pack-20261230-r2/R5_ML_BootInjector-v1.0.0.exe) repairs only the SD-card `EOS_DEVELOP` / `BOOTDISK` markers after a camera format. It **cannot enable BootDisk**.
- The [BootDisk guide](docs/r5/BOOTDISK.md) covers the difference between the camera setting and the card markers, the [boot flowchart](docs/r5/r5-boot-flowchart.png), recovery, and injector safety limits.
- The injector source is in [tools/boot_injector](tools/boot_injector/).

## Getting started

The camera must have **BootDisk already enabled**. If you have previously booted ML from a prepared card on this camera, it is already on. If you have never enabled it, stop here: this release and the card injector cannot enable the camera setting for you.

A boot-capable SD card needs the `EOS_DEVELOP` / `BOOTDISK` markers, `AUTOEXEC.BIN` and the `ML/` folder. A camera format removes the markers and files but does not turn BootDisk off; after formatting, copy the files and use the [boot-marker injector](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5.221-feature-pack-20261230-r2/R5_ML_BootInjector-v1.0.0.exe) to restore the markers.

1. Download the release package (see **Releases** on GitHub).
2. Power off the camera, remove the SD card and back up its contents.
3. Copy the contents of the release's `card/` folder to the card root, keeping the `AUTOEXEC.BIN` and `ML/` layout.
4. If the card was formatted, run the [boot-marker injector](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5.221-feature-pack-20261230-r2/R5_ML_BootInjector-v1.0.0.exe); see [BootDisk](docs/r5/BOOTDISK.md) for the exact rules.
5. Insert the card, power on and open the Magic Lantern menu with the **Trash** button.
6. Open **ML menu › LUT › LUT 胶片库**, select a card and press **SET** (or tap the centre card) to apply it.

For the new feature pack, configure the camera and ML menus as described in [Feature pack](docs/r5/FEATURE-PACK.md). Focus stacking in particular needs the camera's shutter half-press AF moved off the shutter button; this is a Canon menu setting, not something the firmware can change on R5.

LUT library data is user-supplied. The release contains the firmware and LUT Shelf UI assets, but not the third-party LUT blobs. Full details are in [Install](docs/r5/INSTALL.md).

## Build

Requirements: a working Magic Lantern toolchain, `arm-none-eabi-gcc` 15.2.1 (or a compatible version accepted by this tree), GNU Make, Python 3 and a host C compiler.

```bash
# Optional: point at the ARM toolchain
export ARM_BINPATH=/path/to/arm-none-eabi/bin
bash tools/r5/build_main.sh
```

Outputs:

- `platform/R5.221/build/autoexec.bin`
- `platform/R5.221/build/R5_221.sym`

See [Building](docs/r5/BUILDING.md) for details and packaging notes.

## Documentation

- [Install and recovery](docs/r5/INSTALL.md)
- [BootDisk, boot flowchart and boot-card injector](docs/r5/BOOTDISK.md)
- [Boot flowchart image](docs/r5/r5-boot-flowchart.png)
- [Feature pack (2026-12-30)](docs/r5/FEATURE-PACK.md)
- [R5 Pre-Shoot (v0.4.4)](docs/r5/PRESHOOT.md)
- [UI release notes — UI v3, Ximr idle-freeze fix (2027-01-01)](docs/r5/RELEASE-NOTES-2027-01-01-UI-V3-IDLE-FREEZE.md)
- [UI release notes — Obsidian Amber v2 (2026-12-31)](docs/r5/RELEASE-NOTES-2026-12-31-UI-OBSIDIAN.md)
- [R5 Pre-Shoot release notes (2026-12-31)](docs/r5/RELEASE-NOTES-2026-12-31-PRESHOOT.md)
- [Release notes r2 (2026-12-30)](docs/r5/RELEASE-NOTES-2026-12-30-r2.md)
- [Release notes r1 (2026-12-30)](docs/r5/RELEASE-NOTES-2026-12-30.md)
- [LUT Shelf](docs/r5/LUT-SHELF.md)
- [Building](docs/r5/BUILDING.md)
- [Third-party notices](docs/r5/THIRD-PARTY-NOTICES.md)
- [EOS R6 documentation](docs/r6/README.md) — inherited from the upstream port

## Credits

- **Magic Lantern** developers for Magic Lantern and its DIGIC X groundwork.
- **simoneluconi** and contributors to the [Magic Lantern EOS R6 port](https://github.com/simoneluconi/magiclantern-eosr), which provides the base tree and R6 work this fork is built on (snapshot of `main` at commit `e9bd7ff`).
- **WhiteAvocad0** and the [canon-r5-mod](https://github.com/WhiteAvocad0/canon-r5-mod) project for public EOS R5 2.2.1 research.
- Noto Sans SC and Barlow font projects, and the M-Film canister-label project. See [Third-party notices](docs/r5/THIRD-PARTY-NOTICES.md).

## License

GNU General Public License v2.0 — see [`COPYING`](COPYING). Canon and EOS are trademarks of Canon Inc. This project is not affiliated with or endorsed by Canon.
