# Third-party notices

The main firmware is distributed under the GNU General Public License, version 2. See [`COPYING`](../../COPYING).

## Magic Lantern and EOS R6 port

This tree is derived from Magic Lantern and the EOS R6 port at
<https://github.com/simoneluconi/magiclantern-eosr>. Original copyright
notices, licences and source headers are retained in the source tree.

The EOS R5 2.2.1 platform work also references public research from
[canon-r5-mod](https://github.com/WhiteAvocad0/canon-r5-mod). No Canon ROM
dump or Canon firmware is included.

## Fonts

- **Noto Sans SC** — used to generate the `data/fonts/ui24.rbf` and
  `data/fonts/ui48.rbf` UI fonts. Noto Sans SC is licensed under the SIL Open
  Font License 1.1.
- **Barlow** font family — used for the generated Fujifilm simulation labels
  in the LUT Shelf artwork. Copyright 2017 The Barlow Project Authors,
  licensed under the SIL Open Font License 1.1.
- The full SIL Open Font License 1.1 text is in
  [`licenses/OFL-1.1.txt`](licenses/OFL-1.1.txt).

## LUT Shelf canister artwork

The film canister labels in `ML/LUTS/ART` come from the FOSCANS label pack in
the M-Film project:

<https://github.com/HNGSeries/mfilm-canon-film-simulation>

The artwork is distributed under GPL-2.0; the full GPL text is in
[`COPYING`](../../COPYING). The LUT Shelf `ATTRIBUTION.txt` repeats the
source and licence details.

## Third-party LUT data

Third-party LUT files are **not included** in this repository or in the
firmware release. Their licences differ, and some are limited to personal or
educational use. Users are responsible for the LUTs they import.
