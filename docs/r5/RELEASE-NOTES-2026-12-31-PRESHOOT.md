# R5 Pre-Shoot v0.4.4 release notes

Release date: **2026-12-31**  
Release tag: [`r5-preshoot-20261231-v0.4.4`](https://github.com/ThenameTH/R5-MagicLantern/releases/tag/r5-preshoot-20261231-v0.4.4)  
Target: original Canon EOS R5, Canon firmware 2.2.1, with BootDisk enabled.  
Host tool: R5 PreShot 0.2.1.

## What's new

This release publishes the card-based pre-shoot feature together with a host-side frame selector and documentation.

- **Half-press abort:** a real half-press starts a synthetic continuous burst. If the attempt ends without a full press, the firmware waits for the card writes to finish and asks Canon's FileMgr (`FM_RemoveFile`) to delete only the new still images from that attempt. The catalog and playback index are updated, so the deleted frames do not remain in playback without a reboot.
- **Full-press save:** a real full press is caught by the physical SW2 callback hook, recorded as the anchor, and the sequence is kept with an `R5PRE_NNNN.TXT` marker.
- **Host selection:** `tools/r5_preshot/r5_preshot.py` selects about 0.5 s before the anchor plus the anchor and all later marked frames. It never modifies source files.
- **v0.4.4 logging change:** the normal build has `FEATURE_R5_PRESHOT_LOG` disabled. It writes no `ML/R5PRESHOT.LOG` and does not create that file. `R5PRE_NNNN.TXT` markers are still written.
- **Clean source overlay:** the repository adds the pre-shoot integration (`r5_preshoot.c`, build entry, feature switch, GUI hook and SW1/SW2 helper) without re-enabling the older disabled burst-timing/HDR diagnostic probes.

## Hardware validation

The behavioral workflow was tested on an R5 on 2026-12-30 in **v0.4.3**. The behavioral code in v0.4.4 is the same; only the diagnostic log was turned off. The v0.4.4 binary was not re-run through the full hardware test.

Result log excerpts from v0.4.3:

```text
result=ABORT_DELETED base=983 start=984 end=989 deleted=6 failed=0 marker_src=0 marker_age_ms=0 ignored_full=1 phys_hook=1 phys_press=0 phys_release=0
result=SAVED marker=R5PRE_0006.TXT base_file=989 start=990 anchor=997 end=1004 base_shots=50210 anchor_shots=50218 end_shots=50225 marker_src=3 marker_age_ms=0 ignored_full=1 phys_hook=1 phys_press=1 phys_release=1
```

- Pure half-press without a full press: `FM_RemoveFile` deleted 6 new files, 0 failures; playback no longer showed them without a reboot.
- Real full press: the physical SW2 callback hook recorded the marker (`marker_src=3`, `phys_press=1`) and the complete sequence was saved with its marker.
- The normal v0.4.4 firmware was checked to contain the marker format (`R5PRE_%04d.TXT`) and no `ML/R5PRESHOT.LOG`/result-log strings.
- The host selector test suite in the package passes 15 tests.

## Version history

- **v0.4.0:** initial workflow; the ownership flag was cleared too early during stop, so aborted attempts were kept.
- **v0.4.1:** fixed the camera-libc `%u` formatting issue and added a 200 ms guard against synthetic SW2 GUI echoes. The guard still treated a GUI full-release as a fallback.
- **v0.4.2:** removed the full-release fallback entirely and used FIO deletion. FIO removed files, but Canon playback retained stale entries until reboot.
- **v0.4.3:** added the physical SW2 callback hook and switched deletion to catalog-aware `FM_RemoveFile`. The half-press abort and full-press save tests above passed.
- **v0.4.4:** disabled diagnostic log file writes. Functional code is unchanged from v0.4.3.

## Artifacts

Firmware:

```text
autoexec.bin       300,416 bytes   SHA-256 DDF7170ED4A7CE627043D28204870320E523BEAC828E74C48CFC1F3B79471823
R5_221.sym          34,329 bytes   SHA-256 69569C28F81F5EC40F491E376259E4B602749C70852B06F35766B13ACC9A9D91
_bss_end = 0x228400 (below the known-bootable v2 limit of 0x22B400)
```

Release assets:

- [R5_PRESHOT_SUITE.zip](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5-preshoot-20261231-v0.4.4/R5_PRESHOT_SUITE.zip) — 1,227,122 bytes, SHA-256 `F872EC83939A74D738C2BC5FCB473FCDE5412DDFD1E0E49436E9BDF49451D695`
  - Firmware, installable card layout, host tool, tests, clean source overlay, recovery files and documentation.
- [R5_PRESHOT.zip](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5-preshoot-20261231-v0.4.4/R5_PRESHOT.zip) — 30,078 bytes, SHA-256 `60D784FF5866509B44A3FAC2A33DA517F602E1F1AE88E15E1CF628FF5089C55B`
  - Host tool, tests and licence.

## Install and use

See the [R5 Pre-Shoot guide](PRESHOOT.md) for installation, camera settings, camera/host workflow, marker format, safety limits and source map.

The release firmware is the final v0.4.4 build. The repository source carries the pre-shoot integration without re-enabling the older disabled diagnostic probes; a local rebuild may produce a different binary hash.

## Notes and limits

- This is card-based pre-shoot: every frame is written to the SD card first. It is not an in-memory pre-capture.
- Use one SD card, electronic shutter, H+/H drive and LiveView; keep HDR, bracketing, interval shooting, flash and Bulb Timer off. HEIF is not supported by the host selector.
- Automatic cleanup can take seconds to more than ten seconds after an aborted attempt. Do not power off or remove the card during cleanup.
- This is experimental software for the R5 on firmware 2.2.1 only. Keep a recovery card and back up your data. See [BootDisk](BOOTDISK.md) and [Install and recovery](INSTALL.md).

The feature is part of the R5-MagicLantern project and is distributed under GNU GPL v2.0; see `COPYING`.
