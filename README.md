# Magic Lantern for Canon EOS R5 · Firmware 2.2.1

Experimental Magic Lantern build for the original **Canon EOS R5** on **firmware 2.2.1**. It is based on Magic Lantern and the EOS R6 port by simoneluconi; the R5.221 platform adds the LUT Shelf, a touch-friendly Chinese menu UI, and the 2026-12-30 feature pack (image-analysis overlays, exposure/HDR bracketing, Bulb Timer and focus stacking).

> **Revision 2 (2026-12-30):** fixes focus stacking when a CFexpress card is inserted (previous r1 could report Err70 or freeze before the first frame), removes the diagnostic log file (`R5DIAG.TXT`) and removes the `R5 Focus Step Test` development menu. See [Release notes r2](docs/r5/RELEASE-NOTES-2026-12-30-r2.md).

> Unofficial and experimental. Not affiliated with Canon. Use only on an original EOS R5 running firmware 2.2.1. This software can hang the camera or trigger an error; keep a recovery card and back up your data.

## Status

- **Target:** original EOS R5, Canon firmware **2.2.1 only**.
- **Camera validation:** the LUT Shelf path and the 2026-12-30 feature pack were tested on an R5 2.2.1 within the scopes documented in [Feature pack](docs/r5/FEATURE-PACK.md). The broader build is experimental.
- **Scope:** main firmware for R5.221. R6-only high-level features are disabled, and optional modules are not part of this build.
- **Not included:** Canon firmware/ROM dumps, card boot-flag tools, or third-party LUT blobs.

## Features

### Feature pack (2026-12-30)

Four hardware-tested feature groups are included on top of the base R5.221 build. Each is validated only in the scope listed here; see the [Feature pack guide](docs/r5/FEATURE-PACK.md) for menu paths, exact settings and limitations.

- **Image-analysis overlays** — Zebras (with custom thresholds), Spotmeter, False Color, Waveform and Vectorscope over LiveView in **LCD photo 3:2** mode. EVF, movie, HDMI, RAW and playback geometry are not validated.
- **Advanced Bracket (exposure/HDR)** — Exposure (Tv/Ae) bracketing in **M mode** using R5-native 2-byte shutter writes; 2 frames at 1 EV spacing tested with matching readback. ISO/aperture/AE/DOF/flash/Bulb bracketing remain out of scope.
- **Bulb Timer** — dedicated **B/Bulb mode**, manual entry, single-shot drive; 3 s exposure tested. Automatic B-mode entry, M+B and timing calibration are not implemented.
- **Focus stacking** — 3-frame LCD-photo stack tested (lens focus distance 79 → 85 → 92 cm), both without a CF card and with a CFexpress card inserted (recording to SD in the CF test). Requires an AF lens in One-Shot AF, Continuous AF off, single-shot drive, HDR off, and **shutter half-press reassigned to "Metering only"** in Canon's Customize Buttons. See the [Feature pack guide](docs/r5/FEATURE-PACK.md) for the exact menu settings. Automatic restoration to the starting focus is approximate.

Diagnostic file logging is disabled in this release: the firmware does not create or write `ML/LOGS/R5DIAG.TXT`. The `R5 Focus Step Test` development menu from earlier builds is not included.

### Base build features

- **LUT tab** in the Magic Lantern menu:
  - **LUT 胶片库** — full-screen card browser with touch and button navigation, category shelves, and film-canister art.
  - **恢复 Canon 标准色彩** — leave the custom LUT and return to Canon Standard.
  - Applies through Canon's **UserDef1** custom Picture Style slot. Built-in Picture Styles are not overwritten.
- **Menu UI:** dark graphite theme, Chinese localization, touch navigation, and larger UI typography.
- **R5.221 platform port** using R5-specific function addresses and boot/menu data paths.

The LUT Shelf reads the user's own `R5LUTS` library. See [LUT Shelf](docs/r5/LUT-SHELF.md) for the card layout and limits.

## Getting started

The camera must have **BootDisk enabled** and a boot-capable SD card prepared outside this repository. This project does not provide a boot-flag or boot-sector installer.

1. Download the release package (see **Releases** on GitHub).
2. Power off the camera, remove the SD card and back up its contents.
3. Copy the contents of the release's `card/` folder to the card root, keeping the `AUTOEXEC.BIN` and `ML/` layout.
4. Insert the card, power on and open the Magic Lantern menu with the **Trash** button.
5. Open **ML menu › LUT › LUT 胶片库**, select a card and press **SET** (or tap the centre card) to apply it.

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
- [Feature pack (2026-12-30)](docs/r5/FEATURE-PACK.md)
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
