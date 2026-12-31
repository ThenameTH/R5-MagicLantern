# R5 Pre-Shoot (v0.4.4)

Card-based pre-shoot for the original **Canon EOS R5** on firmware **2.2.1**, plus a host-side selector for the saved sequence.

> **Status.** The pure half-press cleanup and real full-press save workflows passed hardware validation on an R5 on 2026-12-30 in v0.4.3. v0.4.4 keeps the same functional code and only disables the diagnostic log. The v0.4.4 binary was not re-run through the full hardware test after that logging-only change.

This is an experimental feature. It can hang the camera or produce an error; keep a recovery card and back up your data. It targets the original R5 running Canon firmware 2.2.1 only.

## What it does

With **Shoot → R5 Pre-shoot** enabled:

1. A real half-press starts a synthetic continuous burst. Canon writes the frames to the card while the shutter is held at half-press.
2. A real full-press marks the anchor. The sequence is kept, and a `R5PRE_NNNN.TXT` marker is written beside the photos.
3. If the attempt ends without a full press, the firmware waits for the camera to finish writing, identifies only the still images created by that attempt, and asks Canon's FileMgr (`FM_RemoveFile`) to delete them. The directory and playback index are updated, so a reboot is not needed to remove them from playback.
4. The host tool reads the marker, copies the frames from about 0.5 s before the anchor plus the anchor and all later marked frames, and never modifies the source files.

This is **not an in-memory pre-capture**. Every frame is written to the card first. If power is removed or the card is pulled before an aborted attempt finishes cleanup, the written frames remain.

## Requirements and settings

- Original EOS R5, Canon firmware **2.2.1**, booting Magic Lantern with the camera's **BootDisk already enabled**. See [BootDisk and the boot card](BOOTDISK.md).
- Validated with **one SD card**. Do not use dual-card recording, and do not insert a CFexpress card for the first check.
- Still-photo mode with **LiveView** on.
- **M or Tv**, shutter **1/250 s or faster**; raise ISO when light is low instead of lowering the shutter speed.
- **Electronic shutter**.
- **H+** (or **H**) continuous drive. Single-shot drive is not supported.
- RAW or RAW+JPEG; JPEG is also accepted. **HEIF is not supported** by the host selector (it reads CR3/JPG only).
- Manual focus, or move AF to the **AF-ON** button, so a half-press does not also start autofocus.
- Turn off HDR, bracketing, interval shooting, flash and the Bulb Timer.
- Configure the camera first, then enable `R5 Pre-shoot`.

## Install

Download the [R5 Pre-Shoot v0.4.4 release](https://github.com/ThenameTH/R5-MagicLantern/releases/tag/r5-preshoot-20261231-v0.4.4) and its `R5_PRESHOT_SUITE.zip`. The package uses the same `card/` layout as the other R5.221 builds.

1. Power off the camera, remove the SD card and back it up.
2. Copy or replace these files on the card:

   ```text
   card/AUTOEXEC.BIN              ->  card root /AUTOEXEC.BIN
   card/ML/modules/R5_221.sym     ->  existing ML/modules/R5_221.sym
   ```

3. Keep the `recovery/` folder from the package. It contains the original r2 files and validated earlier builds, with instructions in `recovery/READ_ME_FIRST.txt`.
4. Insert the card and boot Magic Lantern. Open the ML menu with the **Trash** button, go to the **Shoot** page, and set **R5 Pre-shoot** to **ON**.

The feature is compiled into `AUTOEXEC.BIN`; there is no separate module to load. The normal v0.4.4 firmware does not create `ML/R5PRESHOT.LOG`.

If the camera shows a black screen, a red LED or cannot be shut down: remove the battery, restore the original r2 files `recovery/AUTOEXEC_R2_ORIGINAL.BIN` and `recovery/R5_221_R2_ORIGINAL.sym`, and retry. See [Install and recovery](INSTALL.md) for the wider recovery procedure.

## Camera workflow

The feature is enabled via the normal menu; there is no separate startup app.

1. Confirm the screen shows `R5 Pre-shoot ON: half starts; full saves; abort deletes`.
2. **Save:** half-press for about 0.4–0.6 s, then press the shutter fully and hold for about 0.3–0.5 s. Do **not** full-press within 200 ms of the half-press; that window is protected against synthetic switch echoes.
3. Release the shutter. Wait for the card writes to finish; the screen should show `R5 Pre-shoot: saved N frames (R5PRE_NNNN.TXT)`.
4. **Abort:** half-press for about 0.5–0.8 s and release without ever fully pressing. Wait for cleanup. The screen shows `R5 Pre-shoot: no full press; deleting up to N frames`, then `R5 Pre-shoot: deleted X files (Y failed)`.
5. Wait for `saved` or `deleted` before starting another attempt. Writes and directory deletion are asynchronous.
6. Turn `R5 Pre-shoot` back to **OFF** when ordinary shooting resumes. While it is on, every half-press starts a pre-shoot attempt.

The total attempt window is about **2.0 s** from the half-press; an attempt with no full press is cut off after about **1.5 s**. These values are fixed in the firmware.

## Validation

Hardware logs from v0.4.3 (2026-12-30):

```text
result=ABORT_DELETED base=983 start=984 end=989 deleted=6 failed=0 marker_src=0 marker_age_ms=0 ignored_full=1 phys_hook=1 phys_press=0 phys_release=0
result=SAVED marker=R5PRE_0006.TXT base_file=989 start=990 anchor=997 end=1004 base_shots=50210 anchor_shots=50218 end_shots=50225 marker_src=3 marker_age_ms=0 ignored_full=1 phys_hook=1 phys_press=1 phys_release=1
```

- Pure half-press: Canon FileMgr removed the 6 new files, with 0 failures. Playback no longer showed them without a reboot.
- Real full-press: the physical SW2 callback hook recorded the marker (`marker_src=3`, `phys_press=1`); the sequence was kept and `R5PRE_0006.TXT` was written.
- The v0.4.3 and v0.4.4 feature code is the same; v0.4.4 only turns off the diagnostic log. The v0.4.4 build was checked for the feature markers and the absence of the log strings, and its host test suite passed 15 tests.
- The hardware test's saved sequence is not shipped; exercise the host selection path on a newly saved sequence.

## Host tool

Source and detailed usage are in [tools/r5_preshot](../../tools/r5_preshot/README.md) ([中文说明](../../tools/r5_preshot/README_zh.md)). Python 3.9 or newer is required; no third-party packages or ExifTool are needed.

From the repository root:

```bash
python tools/r5_preshot/r5_preshot.py preshoot "/path/to/DCIM/103CANON" --out "/path/to/selected"
```

From the release package's `host/` directory:

```bash
python r5_preshot.py preshoot "/path/to/DCIM/103CANON" --out "/path/to/selected"
```

Useful options:

```bash
# Pick a specific marker
... --marker "R5PRE_0001.TXT" --out "/path/to/selected"

# Preview the selection without copying
... --dry-run --out "/path/to/selected"

# Limit how much is kept after the full press
... --after 0.3 --out "/path/to/selected"

# Allow same-named output files to be replaced
... --overwrite --out "/path/to/selected"
```

`--before` defaults to 0.5 s. Without `--after`, the tool keeps the anchor and every later frame in the marked range. `--no-recursive` restricts the marker search to one folder. The tool checks SHA-256 of every copied file by default; `--no-verify` skips that check. It never deletes, renames or edits source files.

The `list` and `pick` subcommands remain available for inspecting or manually trimming an existing burst.

## Marker and host output

A marker is a plain-text file next to the photos:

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

`start`/`anchor`/`end` are Canon file numbers. If the anchor file is missing, the tool fails instead of substituting another frame. The shot-count fields are diagnostic; older markers with non-numeric values are still accepted.

The selected frames are copied to the output directory with `manifest.csv` and `manifest.json`; marker-based runs add a `preshoot` section to the JSON manifest.

## Safety limits for automatic deletion

Automatic deletion only runs when all of these checks pass:

- the attempt was started by pre-shoot itself (the synthetic SW2 injection succeeded);
- no full-press marker was received;
- the camera has finished writing and is at `job_state==0` for 200 ms;
- the file-number range is contiguous and stays in one folder with the same prefix;
- no new half-press was seen while waiting to delete;
- there was no file-number wrap or folder switch.

Before deleting, the firmware checks the Canon catalog handle and `FC_GetObjectPath` result for each still image. `.XMP` and other sidecar files outside Canon's catalog are removed with FIO after the catalog entries succeed. If any check fails, the camera keeps the remaining files and shows a message; it does not guess. A new half-press during the cleanup window also makes the camera keep the files to avoid deleting newer photos. **If power is removed or the card is pulled before cleanup, the written frames remain.**

## Logging and diagnostics

Normal builds have `FEATURE_R5_PRESHOT_LOG` disabled, so `ps_log()` is a no-op and v0.4.4 does not create or write `ML/R5PRESHOT.LOG`. The `R5PRE_NNNN.TXT` marker is still written.

Diagnostic file logging can be re-enabled only in a debug build by defining `FEATURE_R5_PRESHOT_LOG` in `platform/R5.221/features.h`. The older burst-timing and HDR/ISO probes are not enabled in this feature's build configuration.

## Source map

- [`platform/R5.221/r5_preshoot.c`](../../platform/R5.221/r5_preshoot.c) — state machine, marker writing and catalog-aware deletion.
- [`platform/R5.221/features.h`](../../platform/R5.221/features.h) — `FEATURE_R5_PRESHOOT` and the optional logging switch.
- [`platform/R5.221/Makefile`](../../platform/R5.221/Makefile) — adds `r5_preshoot.o`.
- [`src/gui.c`](../../src/gui.c) — physical full-press GUI event hook.
- [`src/lens.c`](../../src/lens.c) — `r5_preshoot_sw2_on()` / `r5_preshoot_sw2_off()` inject SW2 while a real half-press owns SW1.
- [`tools/r5_preshot/`](../../tools/r5_preshot/) — host selector and tests.

The prebuilt firmware in the release is the final v0.4.4 build. The source tree carries the pre-shoot integration without re-enabling the older disabled diagnostic probes; a local rebuild can therefore have a different binary hash.

## Build

From the repository root:

```bash
bash tools/r5/build_main.sh
```

Outputs are `platform/R5.221/build/autoexec.bin` and `platform/R5.221/build/R5_221.sym`. See [Building](BUILDING.md).

## Release artifacts

Release tag: [`r5-preshoot-20261231-v0.4.4`](https://github.com/ThenameTH/R5-MagicLantern/releases/tag/r5-preshoot-20261231-v0.4.4)

```text
firmware/autoexec.bin   300,416 bytes
SHA-256 DDF7170ED4A7CE627043D28204870320E523BEAC828E74C48CFC1F3B79471823

firmware/R5_221.sym      34,329 bytes
SHA-256 69569C28F81F5EC40F491E376259E4B602749C70852B06F35766B13ACC9A9D91

_bss_end = 0x228400  (below the known-bootable v2 limit of 0x22B400)
```

The release assets are:

- [R5_PRESHOT_SUITE.zip](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5-preshoot-20261231-v0.4.4/R5_PRESHOT_SUITE.zip) — 1,227,122 bytes, SHA-256 `F872EC83939A74D738C2BC5FCB473FCDE5412DDFD1E0E49436E9BDF49451D695`. Contains the firmware, card layout, host tool and tests, source overlay, recovery files and documentation.
- [R5_PRESHOT.zip](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5-preshoot-20261231-v0.4.4/R5_PRESHOT.zip) — 30,078 bytes, SHA-256 `60D784FF5866509B44A3FAC2A33DA517F602E1F1AE88E15E1CF628FF5089C55B`. Host tool, tests and licence.

Both archives have no machine-local paths in their documentation. The full package manifest is regenerated for each release.

## Limitations

- Card-based pre-shoot only; not in-memory pre-capture.
- Maximum total window 2.0 s; maximum half-press window without a full press 1.5 s. The final window is fixed in firmware.
- SD-card throughput limits longer sequences. A faster card helps.
- Auto-deletion waits for the camera to become idle and can take seconds to more than ten seconds. Do not pull the card or turn the camera off during this time.
- Only CR3/JPG are supported by the host selector; HEIF is not.
- Validated on a single SD card only. CFexpress, dual-card recording and other camera models are not validated.
- This is not the private R5-mod in-memory pre-shoot. It does not use or claim that implementation.

## More documentation

- [R5 Pre-Shoot v0.4.4 release notes](RELEASE-NOTES-2026-12-31-PRESHOOT.md)
- [Host tool README](../../tools/r5_preshot/README.md)
- [Install and recovery](INSTALL.md)
- [BootDisk and the boot card](BOOTDISK.md)
- [Building](BUILDING.md)

This feature is part of the R5-MagicLantern project and is distributed under GNU GPL v2.0; see `COPYING`.
