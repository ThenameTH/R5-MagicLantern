# R5.221 UI v3 — Ximr idle-freeze fix and runtime diagnostics

- Release date: **2027-01-01**
- Release tag: [`r5-ui-obsidian-a-20270101-v3`](https://github.com/ThenameTH/R5-MagicLantern/releases/tag/r5-ui-obsidian-a-20270101-v3)
- Target: original **Canon EOS R5**, firmware **2.2.1**, with **BootDisk enabled**.
- Build: `2027-01-01.R5.221`, commit `e20ba53`, built 2027-01-01 08:38:32 UTC with `arm-none-eabi-gcc` 15.2.1.

**Status:** the final firmware was user-tested on an R5 running 2.2.1 on
2027-01-01. ML menu rendering and Ximr refreshes recovered, and two automatic
display-off/wake cycles did not freeze. See [Camera validation](#camera-validation)
for the exact test window and the scenarios that were not covered. This is a
user report, not an exhaustive automated regression suite. Keep the recovery
files and a card backup.

> **BootDisk is mandatory.** The camera's persistent BootDisk setting must
> already be enabled. The Windows boot-marker injector only repairs SD-card
> markers; it cannot enable the camera setting. See
> [BootDisk and the boot card](BOOTDISK.md).

## Highlights

- **Idle-freeze fix.** ML no longer calls `XimrExe()` from its own redraw task.
  The refresh is dispatched through Canon's CtrlSrv, serialized with Canon's
  own Ximr use, and guarded by the display and winsys refresh state.
- **Correct R5 state handling.** The R6 GUILock “PreparingOSDVram” address is
  invalid on R5 and previously blocked every ML refresh. It is removed from
  the R5 path; CtrlSrv serialization, the `winsys_state` checks, the bounded
  semaphore wait and the retry remain.
- **Runtime diagnostic logging, off by default.** `Debug → R5 诊断日志` can
  enable `ML/LOGS/R5DIAG.TXT` and a GUI freeze dump when a problem is being
  reproduced. With the switch off, the firmware performs no diagnostic logging
  I/O.
- **UI v2 is retained.** The Obsidian Amber (A) menu, LUT Shelf appearance,
  power-on LUT restore, R5 Pre-shoot, host selector and the 2026-12-30 feature
  pack are unchanged. The new Debug menu entry is the only menu addition.

## Idle-freeze fix

The old R5.221 build called `XimrExe()` directly from ML's redraw task. When
Canon was switching the display, rebuilding its Ximr contexts, or its refresh
was deferred/off, that call could wait forever for the GUI coprocessor. ML's
refresh then stopped, buttons and shutter stopped responding, and only a
battery pull recovered the camera.

The final build:

- dispatches ML's refresh through `CtrlSrv_SetTimerAfter()`; `XimrExe()` itself
  runs inside CtrlSrv, serialized with Canon's own Ximr use;
- before calling it, checks that the display is on and that Canon's
  `winsys_state[2]` (transfer deferred) and `winsys_state[4]` (refresh off) are
  both clear;
- takes `winsys_sem` with a 20 ms timeout. If Canon is busy, retries every
  20 ms for at most 50 attempts (about 1 second). If it still cannot run, the
  pending flag is cleared and the redraw task posts the refresh again;
- waits for the posted refresh before converting the next RGB frame.

An intermediate build (`8bcf101`) also checked the R6 GUILock address
`0xF044 - 0x80 + 3`. On R5 2.2.1 that address continuously reads non-zero; with
ML logging enabled, `ximr: done` stayed at 0 and the GUILock-blocked counter
(“osd”) rose from 27 to 1812 while Canon's native menu still worked. `e20ba53`
removes that check for R5. R6 retains its original GUILock check. There is no
verified R5 equivalent of that GUILock state in this release.

## Runtime diagnostic logging

The switch is **ML menu → Debug → R5 诊断日志**. Its config key is
`r5diag.log` and the default is `0` (off).

- **Off:** `r5diag_log()` returns without touching the card; the heartbeat
  writes nothing, and the freeze watchdog posts no CtrlSrv timer.
- **On:** messages are appended to `ML/LOGS/R5DIAG.TXT`. Each line is written
  and the file is closed immediately, so a later hang or battery pull keeps
  what was already written.
- The enable marker is `=== r5diag enabled: … ===`. Heartbeat lines `hb` /
  `hb chg` record free ML malloc, free Canon `AllocateMemory`, task count, LV,
  GUI, display, menu, draw, shoot, low-resolution/LV-raw, LUT and related
  state. They are written immediately when a tracked state changes and at
  least once every 10 seconds.
- An `ximr:` line is written when any of `done`, `defer`, `off`, `sem` or
  `timerfail` changes. `osd` is retained as a diagnostic field; it stays zero
  on R5 in the final build.
- With logging on, if the GUI makes no progress for 8 seconds, the firmware
  writes `ML/LOGS/FREEZEnn.LOG` with task, wait-object, register and stack
  information, then appends the recovery duration when the GUI returns.
- The file is bounded at 2 MiB (deleted on the next boot if exceeded) and
  20,000 lines per boot. Logging adds card writes and is intended for
  troubleshooting only.

## Camera validation

Device: original EOS R5, firmware 2.2.1. Firmware: the exact `e20ba53` build in
this release. The user reported "no problem" after the test.

The final diagnostic run was enabled midway through the session, so its log
covers approximately 213.57–353.73 seconds of uptime (about 140 seconds). Key
lines:

```text
213570 ms === r5diag enabled: 2027-01-01.R5.221 / e20ba53 fix/r5-ximr-ctrlsrv / 2027-01-01 08:38:32 UTC ===
213577 ms ximr: done=481 defer=0 off=0 osd=0 sem=2 timerfail=0
213585 ms hb chg: mem=45304 alloc=4492008 tasks=159 lv=0 gui=1 disp=1 menu=1 draw=0 ... lut=31 lutopen=0
214588 ms ximr: done=484 defer=0 off=0 osd=0 sem=3 timerfail=0
274302 ms lv: 1 -> 0 (prop=1)
281864 ms lv: 0 -> 1 (prop=0)
341984 ms lv: 1 -> 0 (prop=1)
351942 ms lv: 0 -> 1 (prop=0)
```

- Ximr refreshes now execute: `done` was 481 at enable and 484 after closing
  the ML menu and returning to LiveView. `defer`, `off`, `osd` and `timerfail`
  were all zero.
- The ML menu opened (`menu=1`, LUT 31 selected), and LiveView resumed with
  `lv=1`, `draw=1`, `mem=45304` and `tasks=159`.
- Two automatic display-off/wake cycles occurred (274.302 → 281.864 s and
  341.984 → 351.942 s). Memory and task count returned to the same steady
  values and no freeze occurred.
- The earlier `8bcf101` diagnostic log instead showed `done=0` and rising
  `osd`; that is the evidence that the R6 GUILock check was the rendering
  blocker, not a missing refresh.

**Not covered:** EVF eye-sensor switching, video recording, playback, USB/PTP,
other Canon shooting modes and a long soak. The Ximr path is shared by all ML
graphics, so if another mode misbehaves, enable the diagnostic switch, reproduce
it, and provide `ML/LOGS/R5DIAG.TXT` and any `FREEZEnn.LOG`.

## Scope and limits

- Only the original EOS R5 with Canon firmware 2.2.1. Do not install on R5 Mark
  II, R6, R5 C or other firmware versions.
- The camera test above is a targeted user test, not a claim that every menu
  page, EVF mode, movie mode or power path was exhaustively regression-tested.
- The diagnostic build is included in the firmware, but logging is off by
  default. If logging is turned on for a test, turn it back off afterwards.
- The full-card package includes the firmware, base fonts/language data and
  LUT Shelf UI assets, but **no LUT `.BIN` blobs**. The user-supplied `R5LUTS`
  library is not redistributed.
- Submenus retain their existing compact popup geometry. No new font weights
  are added.
- A camera format removes the SD boot markers and the copied files. The
  boot-marker injector restores only the markers; it cannot enable BootDisk.

## Source history

| Commit | Change |
|---|---|
| `23f1d05` | diag: add R5 idle freeze heartbeat and freeze dump |
| `95697bb` | diag: log Canon standby and GUI modes in heartbeat |
| `99f8fd5` | fix: serialize R5 Ximr refresh through CtrlSrv |
| `8bcf101` | feat(r5diag): add runtime menu switch for diagnostic log |
| `e20ba53` | fix(r5): remove invalid R6 GUILock state from Ximr refresh |

`e20ba53` is built from the `fix/r5-ximr-ctrlsrv` branch and is the commit
identified by the firmware's build ID. The release tag adds documentation only.

## Release files

| File | Size | SHA-256 |
|---|---:|---|
| `R5_UI_Obsidian_A_20270101_v3_Overlay.zip` | 1,103,511 | `1FC76C7D9A7092B54EB9ED095A01BD619F237CA242B48B2BA7C1DE815EEBB4C8` |
| `R5_UI_Obsidian_A_20270101_v3_FullCard.zip` | 2,800,809 | `52689D5B122521FAE2D7F5DF533F5719784B2D25C663FF2950B3B7F738D1D5AC` |
| `AUTOEXEC.BIN` | 306,016 | `FE2A742406C34F5F6D13A98C3C6B78EFE2125860F96E200FC95B57989DD9A682` |
| `R5_221.sym` | 34,761 | `26F7B7F0EC12C8B092A21FA03704AFDFC519F8B7C1BD0BBD1428509948EA6C5B` |
| `R5_UI_Obsidian_A_20270101_v3_SHA256SUMS.txt` | 657 | `B678D46D306599E68787B914BB90712C987A4A4940F770990C22A726C65D5BEC` |

Image checks:

- `_bss_end = 0x229E00`, below the known R5 boot limit `0x22B400`, with
  5,632 bytes of margin.
- Version string `2027-01-01.R5.221`; build ID
  `e20ba53 fix/r5-ximr-ctrlsrv`.
- Build produced no additional source warnings; the linker emitted the usual
  RWX LOAD-segment warning.

### Overlay (recommended for an existing card)

Does not format the card and does not touch photos, `R5LUTS`, fonts or scripts.
Replace the two firmware files:

1. Back up the card.
2. Copy `AUTOEXEC.BIN` to the card root, replacing the old file.
3. Copy `ML/modules/R5_221.sym` to `ML/modules/R5_221.sym`.
4. Boot and check the ML menu. The new debug switch is under **Debug → R5 诊断日志**.

### FullCard

Uses the v2 full-card `card/` layout as the base, with the final firmware and
symbol file substituted and the documentation/recovery folders updated. It
includes base fonts, the language pack and `ML/LUTS` UI assets, but no
third-party LUT `.BIN` blobs. Merge its `card/` folder into the card root after
backing up; do not format the card.

### Rollback

Both packages include `recovery/` with two matched sets:

- `recovery/v2/` — the previous Obsidian Amber UI v2. It has the same UI and
  LUT restore but not this Ximr fix.
- `recovery/base/` — the local build of `ce8cb88` before the UI work.

`AUTOEXEC.BIN` and `R5_221.sym` from the same group must be used together. To
return to stock Canon boot, rename/remove `AUTOEXEC.BIN`; BootDisk stays on.
Do not format the card as a first recovery step.

The three preview images are desktop reconstructions of UI v2, not camera
photographs. The UI layout did not change in v3.

## Companion host app

The separate host application [R5 LUT Studio v2.0.0](https://github.com/ThenameTH/r5-lut-studio/releases/tag/v2.0.0)
adds Canon `.pf3` import (direct file or inside a ZIP) and ML LUT Shelf sync.
PF3 import reads the sRGB 33³ table (`0x40001070`) through a locally installed
Canon `EdsCFParse.dll`; the DLL and third-party LUT presets are not
redistributed. The full-card firmware release does not depend on the host app.

## Credits and licence

R5.221 Magic Lantern port, LUT Shelf and UI theme are part of this project
under GNU GPL v2.0; see [COPYING](../../COPYING). LUT library blobs are
user-supplied and not redistributed.
