# R5 PreShot: camera pre-shoot + host-side frame selection

Version 0.2.1  
For the original Canon EOS R5 (firmware 2.2.1) with the R5 Pre-Shoot camera firmware.

## What it does

The camera firmware:

1. starts a synthetic continuous burst when the shutter is really half-pressed;
2. records an anchor when the shutter is really fully pressed;
3. keeps the sequence and writes an `R5PRE_NNNN.TXT` marker next to the photos;
4. when an attempt never receives a full press, asks Canon's FileMgr to delete **only the still images created by that attempt**, after the camera has finished writing.

This tool:

- reads `R5PRE_NNNN.TXT`;
- selects the frames from about 0.5 s before the marker's anchor and the remaining marked sequence;
- copies only those frames to an output directory and checks SHA-256;
- never deletes, renames or edits source files.

The `list` and `pick` commands remain available for inspecting an existing burst or trimming it around a manual moment.

## Requirements

- Python 3.9 or newer;
- no third-party Python packages;
- no ExifTool: the tool has a built-in CR3/JPEG metadata reader.

Camera firmware, installation instructions and recovery material are in the matching `R5_PRESHOT_SUITE` release package. The camera workflow and safety limits are documented in the [R5 Pre-Shoot guide](https://github.com/ThenameTH/R5-MagicLantern/blob/main/docs/r5/PRESHOOT.md).

## Camera-side workflow

1. Start the camera, configure it, then set **Shoot → R5 Pre-shoot** to **ON** in the ML menu.
2. Use still photo mode, LiveView, electronic shutter and H+/H continuous drive. Manual focus or AF on the AF-ON button is recommended so a half-press does not also start autofocus.
3. A real half-press starts card-based continuous shooting at about 20 fps.
4. To keep the sequence, wait at least about 0.2 s after the half-press (0.4–0.6 s on the first test) before fully pressing the shutter. The full press becomes the marker. Release the full/half press to stop.
5. If you release the half-press without ever fully pressing, or hold half-press for about 1.5 s without a full press, the camera stops and deletes the photos from this attempt after writing finishes.
6. After shooting, wait for the card write and directory work to finish. A successful sequence has an `R5PRE_NNNN.TXT` file beside it.
7. Copy the photo directory to a computer with a card reader and run the `preshoot` command.

The current camera-side timing values are fixed in the firmware:

- total shooting window from the half-press: about 2.0 s;
- maximum half-press window without a full press: about 1.5 s;
- after a full press the burst continues until the buttons are released or the total window ends;
- electronic shutter and H+ are recommended; every frame is written to the card first;
- the file-number range for an attempt must be contiguous and stay in one Canon folder. A folder switch or file-number wrap prevents automatic deletion.

## Host side: select by camera marker

```bash
python r5_preshot.py preshoot "/path/to/DCIM/103CANON" --out "/path/to/selected"
```

`preshoot` searches the input directory (recursively by default) for the newest `R5PRE_*.TXT`. It then:

- uses the marker's `anchor` file as the anchor — the last frame completed near the full press;
- by default copies frames from within 0.5 s before the anchor, plus the anchor and every later frame in the marked sequence;
- considers only the `start`..`end` file-number range in the marker, so adjacent old photos or the next burst are not included;
- never modifies the input directory.

Common options:

```bash
# Select a specific marker
python r5_preshot.py preshoot "/path/to/DCIM/103CANON" --marker "R5PRE_0001.TXT" --out "/path/to/selected"

# Show the selection without copying
python r5_preshot.py preshoot "/path/to/DCIM/103CANON" --dry-run --out "/path/to/selected"

# Keep at most 0.3 s after the full press
python r5_preshot.py preshoot "/path/to/DCIM/103CANON" --after 0.3 --out "/path/to/selected"

# Allow overwriting same-named files in the output directory only
python r5_preshot.py preshoot "/path/to/DCIM/103CANON" --overwrite --out "/path/to/selected"
```

`--before` defaults to 0.5 s. If `--after` is omitted, all later frames in the marked sequence are included. `--no-recursive` restricts the input scan to one folder; `--no-verify` skips the SHA-256 check after copying.

### Marker file format

The camera writes a plain-text marker such as:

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

`start`/`anchor`/`end` are four-digit Canon file numbers. If the anchor file is missing, the tool fails instead of choosing another frame. `base_shots`/`anchor_shots`/`end_shots` are diagnostic fields; if they are non-numeric in an older marker, the tool ignores them and still selects by `start`/`anchor`/`end`.

## Older commands: trim an existing burst manually

### Show frame capture times

```bash
python r5_preshot.py list "/path/to/burst/DCIM/100CANON"
```

`list` only reads metadata and copies nothing. `--json` and `--no-recursive` are available.

### Select by timestamp or file

```bash
python r5_preshot.py pick "/path/to/burst/DCIM/100CANON" \
  --anchor "2026-12-30 13:41:09.12" \
  --before 0.2 --after 0 \
  --out "/path/to/burst/selected_0.2s"
```

You can use `--anchor-file "C003.CR3"` or `--latest` instead of a timestamp. `--dry-run` previews the selection.

## Output

The output directory keeps the relative paths of the selected frames and contains:

- the copied CR3/JPG files;
- `manifest.csv`;
- `manifest.json`, which has an additional `preshoot` section for marker-based runs, recording the marker file, file-number range, anchor file, base/anchor/end shots and related details.

The tool checks SHA-256 for every copied file by default. If a same-named file already exists in the output directory, it stops rather than overwriting unless `--overwrite` is given.

## Timing and image quality

- Camera local time comes from EXIF `DateTimeOriginal`; fractional seconds come from `SubSecTimeOriginal`.
- On the tested R5, the CR3 subsecond field has two digits, about 10 ms resolution, and 20 fps burst frames were about 50 ms apart.
- Electronic-shutter RAW is 12-bit. Mechanical/electronic first-curtain H+ is about 12 fps with 13-bit RAW; the 20 fps pre-shoot uses electronic shutter.

## Boundaries and limitations

- **Card-based pre-shoot:** Canon writes every burst frame to the card first. This is not the in-memory pre-capture of the private R5-mod port.
- Auto-deletion happens only when the attempt has **no full-press marker**. It waits for the camera to finish writing and become idle; this can take seconds to more than ten seconds. Do not power off or remove the card before cleanup finishes.
- A new half-press while cleanup is pending triggers a safety check; the camera may keep the files instead of deleting them. This prevents deletion of newer photos. The camera screen reports the state.
- A folder switch, file-number wrap, missing Canon photo folder, or idle timeout aborts deletion and keeps the files with an on-screen message.
- While enabled, every half-press starts a pre-shoot burst. Use AF-ON or manual focus, and turn the feature off when it is not needed.
- The normal v0.4.4 firmware does not write `ML/R5PRESHOT.LOG`. `R5PRE_*.TXT` is the marker required by this tool and is still kept.

## Tests

From this directory:

```bash
python tests/test_r5_preshot.py -v
```

The 15 tests cover CR3/JPEG EXIF time reading, manual timestamp/file trimming, output-collision protection, marker-based automatic selection, before/after window limits, safe failure when the anchor is missing, and tolerance of non-numeric diagnostic fields in older markers.

## Files

- `r5_preshot.py` — command-line tool
- `tests/test_r5_preshot.py` — self-contained tests (synthetic CR3/JPEG containers)
- `README.md` — this file
- `README_zh.md` — Chinese version

The camera firmware, installation instructions and recovery material are in the matching `R5_PRESHOT_SUITE` release package. This tool is part of the R5-MagicLantern project and is distributed under GNU GPL v2.0; see the repository's `COPYING`.
