# R5.221 UI v2 — Obsidian Amber and power-on LUT restore

Release date: **2026-12-31**  
Release tag: [`r5-ui-obsidian-a-20261231-v2`](https://github.com/ThenameTH/R5-MagicLantern/releases/tag/r5-ui-obsidian-a-20261231-v2)  
Target: original **Canon EOS R5**, firmware **2.2.1**, with **BootDisk enabled**.

**Status:** the user reported a successful camera test on an R5 running 2.2.1
(2026-12-31). This is a user report, not an independent automated test suite.
Keep the recovery files and a card backup.

> **BootDisk is mandatory.** The camera's persistent BootDisk setting must
> already be enabled. The Windows boot-marker injector only repairs SD-card
> markers; it cannot enable the camera setting. See
> [BootDisk and the boot card](BOOTDISK.md).

## Highlights

- **Obsidian Amber (A) ML menu theme** — warm graphite chrome, amber accents,
  roomier 44 px logical rows, selected-row capsule and accent mark, ON/OFF
  switch for action rows, card masthead/page counter, and a compact
  `Shoot > R5 Pre-shoot` guide.
- **Matching LUT Shelf** — left-aligned LUT title with amber mark, amber
  category capsule, a quiet inset stage card for film-canister art, warmer
  palette and footer hints. Digital LUT swatches keep their original layout.
- **Power-on LUT restore** — the active LUT is now re-applied once after boot
  instead of only restoring the shelf highlight. Choosing
  **恢复 Canon 标准色彩** writes `00` to `R5LUTS/ACTIVE.TXT`, so the old LUT is
  not restored on the next boot.
- Pre-shoot, host selector, BootDisk handling and LUT application logic were
  not changed by the UI theme. The restore path uses the existing LUT apply
  sequence.

![A menu design preview](ui-obsidian-a-menu.png)

![Obsidian Amber LUT Shelf preview](ui-obsidian-a-lut-portra400.png)

The images above are desktop reconstructions, not camera photographs. The
actual firmware uses the existing RBF fonts. Another shelf example:
[Classic Neg preview](ui-obsidian-a-lut-classicneg.png).

## LUT persistence

`R5LUTS/ACTIVE.TXT` stores the selected two-digit LUT id. A low-priority
`lut.restore` task waits 2.5 s after ML startup, retries an unreadable
selection, then re-applies the id through the existing 83,036-byte UserDef1
blob path. On success the ML menu and LUT Shelf mark that item as in use. If
`ACTIVE.TXT` or its blob is missing, or the LUT Shelf is already open, the
restore is skipped rather than choosing a different LUT.

The selected setting is stored per SD card (`B:/R5LUTS`). It is not written to
camera NVRAM; a different card has its own selection.

## Source

- Baseline: `ce8cb88` — pre-shoot / host selector v0.4.4.
- Theme: `4f4ec55` — `ui: add Obsidian Amber menu theme and refresh LUT Shelf`.
- LUT restore: `14087f2` — `fix(lut): restore active LUT after power-on`.

## Release files

| File | Size | SHA-256 |
|---|---:|---|
| `R5_UI_Obsidian_A_20261231_v2_Overlay.zip` | 1,100,068 | `185E7886A503539F5A306AAF1AF0560E1BA1ECA680E024ED2393C3C0FD5A5AB8` |
| `R5_UI_Obsidian_A_20261231_v2_FullCard.zip` | 2,803,230 | `615776F1FF220E26528D788952C38B53C138DA70D582499D57C0884E70234137` |
| `AUTOEXEC.BIN` | 302,016 | `53BE1A4F9DBCC3980B8176E52C2EDA0B02DDCC74EF3EAF16F04917644C9C9D13` |
| `R5_221.sym` | 34,367 | `B080C873B63F7935E6C936E62A609314E3FA1CEAD5277060E3E941C632BEE4B9` |

### Overlay (recommended for an existing card)

Does not format the card and does not touch photos, `R5LUTS`, `ML/LUTS`, fonts
or scripts. The card needs the existing R5.221 card files, including fonts,
the language pack, and the LUT library.

1. Back up the card.
2. Copy `AUTOEXEC.BIN` to the card root, replacing the old file.
3. Copy `ML/modules/R5_221.sym` to `ML/modules/R5_221.sym`.
4. Boot, open `LUT → LUT 胶片库`, apply a LUT, power off, and power on again.

### FullCard

Based on the 2026-12-30 r2 card layout, with the new firmware and symbol file
substituted. It includes the base fonts, language data and `ML/LUTS` UI
assets, but not third-party LUT `.BIN` blobs. Use it for a new card or when
existing card resources are missing. Merge its `card/` folder into the card
root after backing up; do not format the card.

### Rollback

Both packages include `recovery/` with two matched sets:

- `recovery/v1-a/` — the previous A-theme build without automatic LUT restore.
- `recovery/base/` — the pre-UI local build of `ce8cb88`.

`AUTOEXEC.BIN` and `R5_221.sym` from the same group must be used together.
To return to stock Canon boot, rename/remove `AUTOEXEC.BIN`; BootDisk stays on.
Do not format the card as a first recovery step—it removes the SD boot markers.

## Scope and limits

- Only original EOS R5 + firmware 2.2.1. Do not install on R5 Mark II, R6,
  R5 C or other firmware versions.
- User-reported test covers the R5.221 build on an R5; it is not a claim that
  every menu page, EVF mode, movie mode, sleep/wake path or speed class was
  exhaustively regression-tested.
- Submenus retain their original compact popup geometry; only colors changed.
  No new font weights were added.
- A camera format removes the SD boot markers and the copied files. The
  Windows injector restores only the markers; it does not enable BootDisk.
- The restore uses a fixed startup delay and retries; cards or timing slower
  than the tested case have not been measured.

## Credits and licence

R5.221 Magic Lantern port, LUT Shelf and UI theme are part of this project
under GNU GPL v2.0; see [COPYING](../../COPYING). LUT library blobs are
user-supplied and not redistributed.
