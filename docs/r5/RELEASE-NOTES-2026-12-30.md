# R5 2.2.1 · Feature Pack 2026-12-30

> **Superseded by revision 2:** `r5.221-feature-pack-20261230-r2`. This r1 release can report Err70 or freeze when a CFexpress card is inserted and `Run focus stack` is pressed before the first frame. Use r2 for CFexpress use; r1 is retained for reference.

Release date: 2026-12-30  
Release tag: `r5.221-feature-pack-20261230`  
Validated source tag: `r5.221-feature-pack-20261230-src` (commit `ae65c90`)  
Target: **Canon EOS R5 (original), firmware 2.2.1 only**

## Included

- Magic Lantern build with the R5.221 platform port, Chinese UI, graphite theme and LUT Shelf from the 2026-12-28 release.
- **Image-analysis overlays** over LCD-photo LiveView: Zebras (custom thresholds), Spotmeter, False Color, Waveform, Vectorscope.
- **Advanced Bracket** exposure bracketing in M mode via R5 2-byte shutter writes (validated with 2 frames at 1 EV spacing).
- **Bulb Timer** for the dedicated B/Bulb mode with manual entry and single-shot drive (3 s exposure validated).
- **Focus stacking** for LCD photo: 3-frame stack validated (focus distance 79 → 85 → 92 cm).
- R5 diagnostics log (`ML/LOGS/R5DIAG.TXT`) and the Focus diagnostic entry `R5 Focus Step Test`.
- Required fonts, Chinese language pack, docs and support files.

## Not included

- Canon firmware or ROM dumps.
- BootDisk or card boot-sector tools.
- Third-party LUT blobs (`card/R5LUTS` is a placeholder).
- Optional `.mo` modules.
- Unvalidated bracket types (flash, DOF, ISO, AE compensation, Bulb bracketing).

## Install

1. Back up the SD card.
2. Copy the **contents of `card/`** to the root of a prepared card (BootDisk already enabled), keeping `AUTOEXEC.BIN` and the `ML/` layout.
3. Keep your existing `R5LUTS` library; do not overwrite it with the placeholder.
4. See `docs/r5/INSTALL.md` for full install/recovery steps.

Camera requirements for the new features are in `docs/r5/FEATURE-PACK.md`. In particular, **focus stacking requires the Canon Customize Buttons setting "Shutter button half-press → Metering only"**; ML cannot move AF off the shutter button on R5. Without that setting each stack frame can be refocused.

## Verified on hardware

| Feature | Scope | Result |
|---|---|---|
| Image overlays | LCD photo 3:2 LiveView | Five overlays confirmed on camera |
| Advanced Bracket | M mode, manual ISO, 2 frames, 1 EV Tv bracket | Frames written; raw shutter 107 ↔ 99 readback matches |
| Bulb Timer | Dedicated B mode, manual ISO, single-shot drive, 3 s | `bulb: start duration=3 mode=4` … `bulb: done elapsed=4041` |
| Focus stacking | LCD photo, Step Size=1, front=0, behind=2, steps/picture=5 | Three CR3 files `5A7A0743/744/745.CR3`; focus 79→85→92 cm |

Host verification of the release firmware:

- Clean build from the validated source with `arm-none-eabi-gcc` 15.2.1: passed.
- Stage-1 loader simulation: PASS.
- Boot simulation: stops at the documented hardware/IPC wait; with `--assume-hw-ready`, reaches the R5 CPU0 idle/WFI loop.
- R5 ROM function tests: 18/18 passed.

## Firmware files

- `card/AUTOEXEC.BIN` — 302,368 bytes
  SHA-256 `655086C4D878EDEC1E2401DA5D016D825EEE20733CBE098CF9804C3A088C4B10`
- `card/ML/modules/R5_221.sym` — 34,178 bytes
  SHA-256 `AB6388E4D9075EBF3D539A15AF0836BC06B4487A0C07C42188CA11F4EB311E71`

These are the hardware-validated binaries built from source commit `ae65c90`. The release tag commit contains documentation changes only; rebuilding the same source produces equivalent code.

## Known limitations

- Overlays: only LCD photo 3:2 LiveView geometry was validated. EVF/movie/HDMI/RAW/PLAY are unverified.
- Advanced Bracket: only M-mode Exposure (Tv,Ae) bracketing is enabled and validated. Turn the bracket switch off when not in use.
- Bulb Timer: dedicated B mode only; no automatic B-mode entry, no M+B, no drive writes. Timing is approximate (initial 1000/100 ms constants, not calibrated).
- Focus stacking: only the 3-frame LCD-photo configuration documented in `FEATURE-PACK.md` was validated. Automatic restoration of the exact starting focus is approximate (validated run ended at 85 cm instead of 79 cm). Shutter half-press AF must be reassigned in the Canon camera menu.
- The release remains experimental; keep a recovery card and back up photos.

## Checksums

See `SHA256SUMS.txt`.

## License

GPL-2.0 — see `COPYING`. Not affiliated with Canon. Canon and EOS are trademarks of Canon Inc.
