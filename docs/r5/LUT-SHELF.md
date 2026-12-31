# LUT Shelf

The **LUT** tab is a Magic Lantern menu page for browsing and applying Canon UserDef1 Picture Styles.

## Menu

- **LUT 胶片库** — full-screen LUT Shelf.
- **恢复 Canon 标准色彩** — switch back to Canon Standard.

In the shelf:

- Swipe left/right, or press left/right, to browse the current category.
- Press up/down or tap a category tab to change shelf.
- Tap the centre card or press **SET** to apply the LUT.
- Tapping a neighbouring card only selects it.
- **Back** or **Q** returns to the Magic Lantern menu; **MENU** or a half-shutter closes the menu.

## What is written

Applying a LUT uses Canon's custom Picture Style slot:

1. Write an 83,036-byte blob to `PROP_PC_FLAVOR1_PARAM` (`0x04010001`).
2. Write `1` to `0x04010000`.
3. Switch Picture Style to Standard (`0x81`), wait, then switch to UserDef1 (`0x21`).

Only **UserDef1** is written. Canon's built-in Standard, Portrait, Landscape, Neutral, Faithful, Monochrome, Auto and Fine Detail styles are not overwritten or remapped.

The selected id is also written to `R5LUTS/ACTIVE.TXT`. This is the item highlighted when the shelf opens next time. A low-priority `lut.restore` task waits for Canon's startup work and the card mount to settle, then re-applies that id automatically once after power-on, so the selected LUT returns after a power cycle.

Choosing **恢复 Canon 标准色彩** switches to Standard and writes `00` to `ACTIVE.TXT`; the next boot will not restore a LUT. If the saved blob is missing or unreadable when the boot restore runs, the restore is skipped and the LUT entry will not claim that a LUT is active. Opening the LUT Shelf before the boot task finishes also makes it skip to avoid racing the UI; applying a LUT from the shelf works as before.

## Card files

```text
R5LUTS/
  ACTIVE.TXT                   selected two-digit id
  STUDIO.JSON                  library metadata for LUT Studio
  BLOB/LUT01.BIN … LUT64.BIN   83,036-byte UserDef1 blobs

ML/LUTS/
  SHELF.TXT                    UI metadata, one line per item
  ART/NNM.BIN                  main card sprite
  ART/NNT.BIN                  neighbour thumbnail
  ATTRIBUTION.txt
```

`SHELF.TXT` has a header line followed by:

```text
id|menu name|title|brand|iso|process|category|art|description
```

Categories are `C` (colour), `S` (slide), `B` (black-and-white), `N` (cine) and `D` (digital/custom). The shelf supports up to **64** items and reads at most 8 KB of metadata.

Each sprite uses the `LSPR` format:

```text
char   magic[4]       "LSPR"
u16    version        1
u8     kind           0 = canister, 1 = colour swatch
u8     ncolors
u16    width
u16    height
u16    reserved
u8     palette[ncolors][3]
u8     pixels[width * height]
```

Pixels are palette indices; `0xFF` is transparent. Main sprites use up to 80 colours, thumbnails up to 40. The current assets use 340×200 main cards and 180×106 thumbnails.

## LUT library

The firmware does not generate LUT data. LUT blobs are user-supplied `.cube` conversions. The repository and firmware release do not redistribute third-party LUT files; their licences vary, and some are personal-use only.
