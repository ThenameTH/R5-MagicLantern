# R5 2.2.1 Feature Pack (2026-12-30)

This feature pack extends the R5.221 LUT Shelf release with four hardware-tested feature groups:

1. Image-analysis overlays over LiveView
2. Advanced Bracket exposure/HDR bracketing
3. Bulb Timer
4. Focus stacking

The release is experimental. It targets only the **original Canon EOS R5 on firmware 2.2.1**. Keep a card backup and a recovery card. Each feature below was validated only in the camera mode, settings and scope listed. Anything not listed remains unverified and may hang the camera or produce an error.

> **BootDisk prerequisite:** the camera's persistent `BootDisk` flag must already be enabled. Boot markers or `AUTOEXEC.BIN` on the SD card cannot enable it. See [BootDisk and the boot card](BOOTDISK.md).

> This revision (r2) is built from source commit `5747d5d` and includes the CFexpress focus-stacking trigger fix from commit `d93691f`. The diagnostic log file and the `R5 Focus Step Test` development menu from earlier builds are removed.

## 1. Image-analysis overlays

**Menu:** `Overlays`

- `Global Draw` — master overlay switch; enable it first.
- `Zebras` — overexposure/underexposure zebras with custom thresholds (`Overexposure`, `Underexposure`, thresholds as percentages).
- `Spotmeter`
- `False Color`
- `Waveform`
- `Vectorscope`

**Validated scope:** original R5, firmware 2.2.1, **LCD photo mode at 3:2 LiveView**. All five overlays (Zebras, Spotmeter, False Color, Waveform, Vectorscope) were confirmed on the camera. The overlay draw switches were off at the end of validation; turn on only the overlays you want.

Not validated:

- EVF, movie mode, HDMI output, RAW-only overlay geometry, playback mode.
- Hardware zebras (`FEATURE_ZEBRA_FAST`) are disabled; the validated Zebras are the image-analysis (software) overlays.

## 2. Advanced Bracket (exposure/HDR bracketing)

**Menu:** `Shoot` → `Advanced Bracket`

**Validated scope:** original R5, firmware 2.2.1, **M mode with manual ISO**, R5-native 2-byte Code768 shutter writes. Tested sequence: Bracket type `Exposure (Tv,Ae)`, `Frames = 2`, `EV increment = 1 EV`, `ISO shifting = OFF`, `2-second delay` off. The camera took both frames and the shutter readback matched the requested bracket (raw shutter 107 ↔ 99, a 1 EV difference).

Notes and limits:

- Only **Exposure (Tv,Ae)** bracketing in M mode is enabled and validated.
- `Exposure (Flash)` and `DOF (Aperture)` bracket types, ISO bracketing, aperture writes, exposure-compensation writes and Bulb bracketing are not validated on R5 and should not be used.
- The bracket switch is stored in `ML/SETTINGS/magic.cfg`. Turn `Advanced Bracket` off after use so an ordinary single shot does not start a sequence.
- The validated test used a static sequence of 2 frames; keep `ISO shifting` off and use M mode with manual ISO.

## 3. Bulb Timer

**Menu:** `Shoot` → `Bulb Timer`

- `Exposure duration` — duration of the generated exposure (validated: 3 s).
- `Display during exposure` — use `Don't change` for the validated configuration.
- Turn the `Bulb Timer` master switch ON after setting the duration.

**Trigger:** half-press and hold for at least 1 second while in the dedicated B/Bulb mode; release after the prompt/beep. The camera then runs the timed exposure.

**Validated scope:** original R5, firmware 2.2.1, **dedicated B/Bulb mode** (camera mode 4), LCD LiveView, manual ISO, **single-shot drive**, HDR bracketing off. A 3 s Bulb Timer exposure completed with the validated sequence:

```text
bulb: start duration=3 drive=0 mode=4
sw12: call SW1 on
sw12: call SW2 on
bulb: done elapsed=4041
```

The elapsed time includes SW12 latency and is not calibrated to the millisecond; treat the result as an approximate timed Bulb exposure.

Not supported / not validated:

- M mode with Bulb shutter (Tv 0xDF00) — use the dedicated B/Bulb mode.
- Automatic switching into B mode by ML — enter B mode on the camera dial manually.
- Non-single-shot drive; the timer refuses to trigger (and turns off Bulb Timer after use if you leave it, so turn it off manually when finished).
- Timing calibration beyond the current initial constants.

## 4. Focus stacking

**Menus:**

- `Focus` → `Focus Settings` → `Step Size`
- `Focus` → `Focus Stacking` → `Num. pics in front`, `Num. pics behind`, `Focus steps / picture`, `Run focus stack`

### Required camera and ML setup (validated)

- Photo **M** mode, **LCD LiveView**.
- AF lens, AF operation **One-Shot AF**, **Continuous AF OFF**.
- **Single-shot drive** (ML cannot set drive mode on R5; set it on the camera).
- HDR bracketing **OFF**.
- **Shutter half-press must not autofocus.** On R5, ML's AF-button reassignment is a no-op, so the camera's own menu must be used: Canon menu → **Customize Buttons** (shooting) → **Shutter button half-press** → **Metering only** (not "Metering and AF start"). Assign AF start to the AF-ON or `*` button if you want to focus with a back button.
- Focus on a near/mid subject (validated around 0.5–1.5 m) before starting; if you remove AF from the shutter, focus with the back button first.

### Validated stack settings

- `Focus` → `Focus Settings`: **Step Size = 1**.
- `Focus` → `Focus Stacking`:
  - `Num. pics in front` = **0**
  - `Num. pics behind` = **2**
  - `Focus steps / picture` = **5**
- Select `Run focus stack` and press SET. Do not touch the camera or open the ML menu while it runs.
- Wait for `Focus stack done!` and the completion beep. The validated run took three frames with lens focus distance **79 → 85 → 92 cm**; the three CR3 files were written about 7 s apart. The same 3-frame flow was also validated with a **CFexpress card inserted** (recording set to SD in that run). Up to roughly 60 s may be needed because the R5 drive moves slowly and the firmware adapts its step amplitude automatically.

### How the R5 focus path works

- R5 does not report `PROP_LV_FOCUS_DONE`; completion is derived from lens `focus_dist` / `near` / `far` changes (with `focusPos` as a coarse fallback).
- The validated drive property is `PROP_LV_LENS_DRIVE_REMOTE` (0x80050013), 4 bytes, values 1–3 (near) and 0x8001–0x8003 (far), gated by the R5 DAF VdStable state and the LensIf/Camif send conditions. These are checked read-only; no gate or state property is written.
- Because the remote drive moves little per request, `lens_focus()` escalates amplitude 1 → 2 → 3, sends up to `max(steps, 4)` requests per amplitude while the lens is idle, and stops at the first detected focus-range change.
- Automatic return to the starting focus uses the actual number of signed requests, but not their amplitude. In the validated run, focus returned from 92 cm to 85 cm, not to the original 79 cm. The three photos are unaffected; refocus manually after the stack if you need the original position.

### Not validated / known limits

- Only the 3-frame LCD-photo configuration above was tested. Other step sizes, frame counts, EVF/movie, other drive modes, or HDR + stacking combinations are not validated.
- Exact restoration of the starting focus position is approximate.
- Stacking was validated with CFexpress inserted and recording set to SD. Recording stacking frames to the CFexpress card itself was not separately validated.
- The camera must remain in single-shot drive; ML's drive-mode write is not whitelisted on R5.

## Diagnostic logging

Diagnostic file logging was removed in the 2026-12-30 r2 feature-pack build, so that build does not create `ML/LOGS/R5DIAG.TXT`. The later 2027-01-01 UI v3 build adds an optional runtime logger, off by default, under **ML menu → Debug → R5 诊断日志**; see the [UI v3 release notes](RELEASE-NOTES-2027-01-01-UI-V3-IDLE-FREEZE.md). For a problem on the current UI v3 build, describe the camera mode, lens, AF settings and exact menu settings used; enable the diagnostic switch first if you want a log.

New feature menu names may appear in English even when the Chinese UI is active: `Advanced Bracket`, `Bulb Timer`, `Focus Stacking`.

## Validation summary

| Feature | Camera | Firmware | Validated scope | Result |
|---|---|---|---|---|
| Image overlays | EOS R5 | 2.2.1 | LCD photo 3:2 LiveView; five overlays | Pass, user-confirmed |
| Advanced Bracket | EOS R5 | 2.2.1 | M mode, manual ISO, 2-frame 1 EV Tv bracket | Pass, log + readback |
| Bulb Timer | EOS R5 | 2.2.1 | Dedicated B mode, manual ISO, single-shot drive, 3 s | Pass, log + user-confirmed |
| Focus stacking | EOS R5 | 2.2.1 | LCD photo, 3 frames, config above; without CF and with CFexpress inserted (recording to SD) | Pass: three CR3 files each; focus 79→85→92 cm without CF; stack end index=2 with CF |

The rest of the Magic Lantern feature tree remains experimental. Not included in this release: Canon firmware/ROM dumps, BootDisk/boot-sector tools, third-party LUT blobs, optional modules.
