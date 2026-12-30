# BootDisk, the boot card, and the R5 boot-marker injector

**Target:** original Canon EOS R5, firmware 2.2.1 only. This document explains
why the camera's **BootDisk** setting is mandatory, what is stored on the SD
card, and how to restore the card markers after a camera format.

> **BootDisk must already be enabled in the camera before ML can load.**
> BootDisk is a persistent camera setting (BootInfo/NVRAM), not a file on the
> card. No SD-card marker, `AUTOEXEC.BIN`, or card injector can make ML boot
> while BootDisk is off. The card injector repairs **only the SD-card markers**;
> it cannot enable BootDisk.

## What lives where

| Item | Location | Cleared by camera format? | Can the injector fix it? |
|---|---|---|---|
| `BootDisk` enable flag | Camera body (BootInfo/NVRAM) | No | **No** |
| `EOS_DEVELOP` / `BOOTDISK` boot markers | SD card partition boot area | Yes | **Yes** |
| `AUTOEXEC.BIN` and `ML/` | SD card filesystem (root) | Yes | No — copy them from the release |
| `R5LUTS/` user LUT library | SD card filesystem | Yes | No — restore from your backup |

A card that has already booted ML on this camera proves that BootDisk is
already enabled. If BootDisk has never been enabled on the camera, it must be
enabled by a separate camera-side procedure; neither this release nor the
injector can do it.

## Boot flow

![EOS R5 boot flow](r5-boot-flowchart.png)

The boot loader checks the **camera's BootDisk setting first**. Only if it is
on does it inspect the SD card for `EOS_DEVELOP` / `BOOTDISK`, then look for
`AUTOEXEC.BIN`. If any of those steps fails, the camera boots Canon's firmware
normally.

ML is loaded during the boot-loader stage and runs alongside Canon's firmware;
it does not replace Canon firmware. The boot card is the SD card. CFexpress
does not participate in `AUTOEXEC.BIN` booting.

## Restoring the markers after a camera format

1. **Verify BootDisk is on.** If the camera has previously booted ML from a
   prepared card, it is on. Otherwise stop and enable it first by the separate
   camera-side procedure.
2. Copy `AUTOEXEC.BIN` and the `ML/` folder from the release's `card/` folder
   to the SD card root.
3. Run the Windows GUI
   [R5_ML_BootInjector-v1.0.0.exe](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5.221-feature-pack-20261230-r2/R5_ML_BootInjector-v1.0.0.exe)
   as administrator.
4. Select the card, verify the drive letter, capacity and model, then click
   **注入引导标记** (Inject boot markers).
5. Remove and reinsert the card. The camera can then boot ML normally.

The injector also has a **清除引导标记** (clear markers) button and writes a
backup of the MBR and 24-sector boot area under
`%LOCALAPPDATA%\R5BootInjector\backups\` before writing. It does not copy
`AUTOEXEC.BIN` or `ML/`.

### Download and checksum

- **Windows GUI:** [R5_ML_BootInjector-v1.0.0.exe](https://github.com/ThenameTH/R5-MagicLantern/releases/download/r5.221-feature-pack-20261230-r2/R5_ML_BootInjector-v1.0.0.exe)
- **Size:** 11,081,028 bytes
- **SHA-256:** `CF8114AE64D4E97F3497A2C0EAFE5055BD5961C3C72A7C85D83DE629FC5381C5`
- **Source and build instructions:** [tools/boot_injector](../../tools/boot_injector/README.md)

The executable is unsigned; Windows SmartScreen may warn. Verify the SHA-256
before running it. Use only on the SD card you intend to make bootable.

## Injector safety rules and limits

- Only lists removable cards (`MediaType = Removable Media`, or SD/MMC
  interface); fixed disks and ordinary USB hard drives are excluded.
- Only accepts a **single-partition MBR** card with **512-byte sectors** and
  **FAT32 or exFAT**.
- Rejects GPT, multi-partition cards, no partition table, NTFS/FAT16/FAT12 and
  4K-sector cards.
- Requires the MBR, Windows partition report and boot-sector geometry to agree.
- Locks and temporarily dismounts the volume before writing.
- Writes only the marker sectors and exFAT checksum sectors:
  - FAT32: primary boot sector only.
  - exFAT: main and backup boot regions, marker sectors 0/12 and checksum
    sectors 11/23.
- Saves a backup first, flushes, reads back and verifies; a readback mismatch is
  reported as an error and the backup path is shown.
- Does **not** write the partition table, FAT, photo files, LUTs or ML files.
- Does **not** enable or disable the camera's BootDisk setting.

Offline verification covers a real 128 GB exFAT boot-area backup (injection
matches the previously validated `bootarea.after.bin` byte for byte), a 32 GB
FAT32 boot-area backup, MBR refusal tests and the Win32 raw-file read/write
path. The packaged GUI was smoke-tested. A write to a physical SD card has not
been performed by the maintainer; use a spare/recovery card for the first test
and keep the backup directory.

## Why the boot area is per-card, not per-camera

The markers are fixed strings at fixed offsets, but the rest of the boot area is
specific to the card and its format: partition start/size, FAT/exFAT geometry,
volume serial, volume label, boot code, backup boot sector and exFAT checksums
can all differ. Do not copy one card's full boot area to another card. The
injector reads the target card's own boot area and changes only the marker
fields (plus the required exFAT checksums). A prepared card can be used in
another R5 running 2.2.1 with BootDisk enabled; BootDisk itself is per-body.

## Recovery

- Camera does not start or shows an error: power off, remove the battery for at
  least 10 seconds, then start without the SD card to confirm normal Canon
  operation.
- Rename or remove `AUTOEXEC.BIN` on a computer; the camera will boot Canon
  normally while BootDisk remains enabled.
- Do **not** format the card as the first recovery step. Formatting removes the
  markers, `AUTOEXEC.BIN` and `ML/`. If you do format, restore the files and use
  the injector to put the markers back.
- Restore a known-good card backup if available.
