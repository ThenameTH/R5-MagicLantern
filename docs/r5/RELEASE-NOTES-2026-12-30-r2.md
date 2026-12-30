# R5 2.2.1 · Feature Pack 2026-12-30 (revision 2)

Release date: 2026-12-30  
Release tag: `r5.221-feature-pack-20261230-r2`  
Supersedes: `r5.221-feature-pack-20261230` (r1)  
Source commit: `5747d5d` (includes the CFexpress focus-stacking trigger fix `d93691f`)  
Target: **Canon EOS R5 (original), firmware 2.2.1 only**

> **Required: BootDisk must already be enabled in the camera.** Card markers (`EOS_DEVELOP` / `BOOTDISK`) and `AUTOEXEC.BIN` cannot bypass a disabled BootDisk. The boot-marker injector only repairs the SD card; it cannot enable BootDisk. See [BootDisk and the boot card](BOOTDISK.md).

## What changed in r2

- **CFexpress focus-stacking fix.** With a CFexpress card inserted, pressing `Focus -> Focus Stacking -> Run focus stack` in r1 could report Err70 or freeze immediately, before any photo. The cause was `run_in_separate_task()` / `task_create()` hanging in that card configuration. r2 no longer creates a task for the stack trigger: the menu action queues a request, and the existing `shoot_task` loop starts the stack after the menu closes and 1 s has passed.
- **Validated with CFexpress inserted.** With the r2 build, a CFexpress card inserted, and recording set to SD, `Run focus stack` completed 3 frames (CR3 files `5A7A0768.CR3`, `5A7A0769.CR3`, `5A7A0770.CR3`, written to SD), with `stack: end index=2`. Without CF the validated 3-frame stack (focus 79 → 85 → 92 cm) remains unchanged. Ordinary photos to CF and to SD both work.
- **Diagnostic logging removed.** The `R5DIAG.TXT` file logger is gone from the release build; the firmware does not create or write `ML/LOGS/R5DIAG.TXT` and performs no diagnostic file I/O. `r5diag_log()` is a no-op stub.
- **Development probe removed.** The `Focus -> R5 Focus Step Test` debug menu item (which also used the task-creation path and is not needed for normal use) is no longer included.

## Included features (unchanged scope)

- Magic Lantern build with the R5.221 platform port, Chinese UI, graphite theme and LUT Shelf from the 2026-12-28 release.
- **Image-analysis overlays** over LCD-photo LiveView: Zebras (custom thresholds), Spotmeter, False Color, Waveform, Vectorscope.
- **Advanced Bracket** exposure bracketing in M mode via R5 2-byte shutter writes (validated with 2 frames at 1 EV spacing).
- **Bulb Timer** for the dedicated B/Bulb mode with manual entry and single-shot drive (3 s exposure validated).
- **Focus stacking** for LCD photo: 3-frame stack validated without CF and with CFexpress inserted (recording to SD).
- Required fonts, Chinese language pack, LUT Shelf assets, docs and support files.

## Not included

- Canon firmware or ROM dumps.
- BootDisk enable/disable tools for the camera. The separate boot-marker injector repairs only the SD-card markers.
- Third-party LUT blobs (`card/R5LUTS` is a placeholder).
- Optional `.mo` modules.
- Unvalidated bracket types (flash, DOF, ISO, AE compensation, Bulb bracketing).

## BootDisk and boot-card helpers (post-release addition)

- [BootDisk and the boot card](BOOTDISK.md) — mandatory camera setting, card markers, recovery and the [boot flowchart](r5-boot-flowchart.png).
- [R5_ML_BootInjector-v1.0.0.exe](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5.221-feature-pack-20261230-r2/R5_ML_BootInjector-v1.0.0.exe) — Windows GUI that restores the SD-card markers after a camera format. It cannot enable BootDisk and does not copy `AUTOEXEC.BIN` or `ML/`. Source: [tools/boot_injector](../../tools/boot_injector/).

## Install

1. Back up the SD card.
2. Copy the **contents of `card/`** to the root of a prepared card (BootDisk already enabled), keeping `AUTOEXEC.BIN` and the `ML/` layout.
3. Keep your existing `R5LUTS` library; do not overwrite it with the placeholder.
4. See `docs/r5/INSTALL.md` for full install/recovery steps.

Camera requirements for the new features are in `docs/r5/FEATURE-PACK.md`. In particular, **focus stacking requires the Canon Customize Buttons setting "Shutter button half-press → Metering only"**; ML cannot move AF off the shutter button on R5.

## Verified on hardware

| Feature | Scope | Result |
|---|---|---|
| Image overlays | LCD photo 3:2 LiveView | Five overlays confirmed on camera |
| Advanced Bracket | M mode, manual ISO, 2 frames, 1 EV Tv bracket | Frames written; raw shutter 107 ↔ 99 readback matches |
| Bulb Timer | Dedicated B mode, manual ISO, single-shot drive, 3 s | `bulb: start duration=3 mode=4` … `bulb: done elapsed=4041` |
| Focus stacking (no CF) | LCD photo, Step Size=1, front=0, behind=2, steps/picture=5 | Three CR3 files `5A7A0743/744/745.CR3`; focus 79→85→92 cm |
| Focus stacking (CFexpress inserted, recording to SD) | r2, 3 frames | Three CR3 files `5A7A0768/0769/0770.CR3`; stack completed (`stack: end index=2`) |

Host verification of the release firmware:

- Clean build from source commit `5747d5d` with `arm-none-eabi-gcc` 15.2.1: passed.
- Stage-1 loader simulation: PASS.
- Boot simulation: stops at the documented hardware/IPC wait; with `--assume-hw-ready`, reaches the R5 CPU0 idle/WFI loop.
- R5 ROM function tests: 18/18 passed.
- Binary string check: `R5DIAG` / `R5DIAG.TXT` and `R5 Focus Step Test` absent; `Focus Stacking` / `Run focus stack` present.

## Firmware files

- `card/AUTOEXEC.BIN` — 295,232 bytes
  SHA-256 `1AF4D06EC91DD7375CF06F38C7EE59343E99711D4590A390BFC6C82B743D1897`
- `card/ML/modules/R5_221.sym` — 34,212 bytes
  SHA-256 `4A09F9BAAEDC4085BE3031009C3CE0B891FF1CEC5F97BD73A394EFE378D05B78`

These are the hardware-validated r2 binaries (CF fix plus diagnostic logging removed). The release tag points to the documentation commit on top of the same code.

## Known limitations

- Overlays: only LCD photo 3:2 LiveView geometry was validated. EVF/movie/HDMI/RAW/PLAY are unverified.
- Advanced Bracket: only M-mode Exposure (Tv,Ae) bracketing is enabled and validated. Turn the bracket switch off when not in use.
- Bulb Timer: dedicated B mode only; no automatic B-mode entry, no M+B, no drive writes. Timing is approximate (initial 1000/100 ms constants, not calibrated).
- Focus stacking: only the 3-frame LCD-photo configuration documented in `FEATURE-PACK.md` was validated. Automatic restoration of the exact starting focus is approximate. Shutter half-press AF must be reassigned in the Canon camera menu. Stacking while recording to CFexpress itself (rather than SD) was not separately validated.
- Diagnostic logging is intentionally absent in r2; no R5DIAG.TXT log is written.
- The release remains experimental; keep a recovery card and back up photos.

## Checksums

See `SHA256SUMS.txt`.

## License

GPL-2.0 — see `COPYING`. Not affiliated with Canon. Canon and EOS are trademarks of Canon Inc.
