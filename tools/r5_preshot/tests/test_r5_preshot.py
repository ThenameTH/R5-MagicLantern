#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Self-contained tests for r5_preshot.py (synthetic CR3/JPEG containers)."""

from __future__ import annotations

import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

import r5_preshot  # noqa: E402


CR3_UUID = bytes.fromhex("85c0b687820f11e08111f4ce462b6a48")


def _box(kind: bytes, payload: bytes) -> bytes:
    return struct.pack(">I4s", 8 + len(payload), kind) + payload


def make_tiff(date_text: str, subsec_text: str | None) -> bytes:
    """Build a small little-endian TIFF with DateTimeOriginal and subseconds."""
    date_bytes = date_text.encode("ascii") + b"\x00"
    subsec_bytes = (
        subsec_text.encode("ascii") + b"\x00" if subsec_text is not None else None
    )

    # Header (8) -> IFD0 (18) -> ExifIFD (30 for two tags) -> strings.
    ifd0_offset = 8
    ifd0_size = 2 + 12 + 4
    exif_offset = ifd0_offset + ifd0_size
    exif_count = 2 if subsec_bytes is not None else 1
    exif_size = 2 + 12 * exif_count + 4
    extra_offset = exif_offset + exif_size

    data = bytearray()
    data += b"II" + struct.pack("<HI", 42, ifd0_offset)

    # IFD0: one ExifIFD pointer.
    data += struct.pack("<H", 1)
    data += (
        struct.pack("<HHI", 0x8769, 4, 1)
        + struct.pack("<I", exif_offset)
    )
    data += struct.pack("<I", 0)
    assert len(data) == exif_offset

    date_value_offset = extra_offset
    extra = bytearray(date_bytes)

    # ExifIFD entries.
    data += struct.pack("<H", exif_count)
    data += (
        struct.pack("<HHI", 0x9003, 2, len(date_bytes))
        + struct.pack("<I", date_value_offset)
    )
    if subsec_bytes is not None:
        if len(subsec_bytes) <= 4:
            field = subsec_bytes.ljust(4, b"\x00")
        else:
            field = struct.pack("<I", extra_offset + len(extra))
            extra += subsec_bytes
        data += struct.pack("<HHI", 0x9291, 2, len(subsec_bytes)) + field
    data += struct.pack("<I", 0)

    assert len(data) == extra_offset
    data += extra
    return bytes(data)


def make_jpeg(tiff: bytes) -> bytes:
    payload = b"Exif\x00\x00" + tiff
    app1 = b"\xff\xe1" + struct.pack(">H", len(payload) + 2) + payload
    return b"\xff\xd8" + app1 + b"\xff\xda\x00\x02"


def make_cr3(tiff: bytes) -> bytes:
    ftyp = _box(b"ftyp", b"crx \x00\x00\x00\x00")
    cmt2 = _box(b"CMT2", tiff)
    uuid_box = _box(b"uuid", CR3_UUID + cmt2)
    moov = _box(b"moov", uuid_box)
    return ftyp + moov


@contextlib.contextmanager
def quiet():
    with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(
        io.StringIO()
    ):
        yield


class MetadataTests(unittest.TestCase):
    def test_tiff_date_and_centiseconds(self) -> None:
        capture = r5_preshot._parse_exif_datetime(
            make_tiff("2026:12:30 13:41:09", "12")
        )
        self.assertEqual(capture.taken.isoformat(), "2026-12-30T13:41:09.120000")
        self.assertEqual(capture.subsec_digits, 2)
        self.assertEqual(capture.resolution_ms, 10.0)
        self.assertIn("DateTimeOriginal", capture.source)

    def test_tiff_without_subseconds(self) -> None:
        capture = r5_preshot._parse_exif_datetime(
            make_tiff("2026:12:30 13:41:09", None)
        )
        self.assertEqual(capture.subsec_digits, 0)
        self.assertEqual(capture.resolution_ms, 1000.0)

    def test_cr3_and_jpeg_metadata(self) -> None:
        tiff = make_tiff("2026:12:30 13:41:08", "77")
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            cr3 = folder / "A.CR3"
            jpg = folder / "A.JPG"
            cr3.write_bytes(make_cr3(tiff))
            jpg.write_bytes(make_jpeg(tiff))
            cr3_time = r5_preshot.read_capture_time(cr3)
            jpg_time = r5_preshot.read_capture_time(jpg)
        self.assertEqual(cr3_time.taken, jpg_time.taken)
        self.assertEqual(cr3_time.taken.microsecond, 770000)
        self.assertEqual(jpg_time.subsec_digits, 2)

    def test_jpeg_with_embedded_preview_is_ignored(self) -> None:
        # Parser should stop at SOS and use the first APP1 Exif block, even
        # when the file contains more bytes after it.
        tiff = make_tiff("2026:12:30 13:41:08", "77")
        data = make_jpeg(tiff) + b"not really scan data\xff\xd8\xff\xe1"
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "A.JPG"
            path.write_bytes(data)
            capture = r5_preshot.read_capture_time(path)
        self.assertEqual(capture.taken.microsecond, 770000)


class EndToEndTests(unittest.TestCase):
    def _make_burst(self, folder: Path) -> list[Path]:
        names = ["A.CR3", "B.CR3", "C.CR3", "D.CR3"]
        fractional = ["00", "10", "20", "30"]
        paths = []
        for name, fraction in zip(names, fractional):
            path = folder / name
            path.write_bytes(
                make_cr3(make_tiff("2026:12:30 13:41:09", fraction))
            )
            paths.append(path)
        return paths

    def test_pick_window_by_time(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "burst"
            folder.mkdir()
            sources = self._make_burst(folder)
            output = base / "selected"
            with quiet():
                result = r5_preshot.main(
                    [
                        "pick",
                        str(folder),
                        "--anchor",
                        "2026-12-30 13:41:09.20",
                        "--before",
                        "0.15",
                        "--after",
                        "0",
                        "--out",
                        str(output),
                        "--no-verify",
                    ]
                )
            self.assertEqual(result, 0)
            self.assertEqual(
                sorted(path.name for path in output.glob("*.CR3")),
                ["B.CR3", "C.CR3"],
            )
            self.assertTrue(all(path.exists() for path in sources))
            manifest = json.loads(
                (output / "manifest.json").read_text(encoding="utf-8")
            )
            self.assertEqual(manifest["scanned"], 4)
            self.assertEqual(manifest["selected"], 2)
            selected = [
                frame["relative_file"]
                for frame in manifest["frames"]
                if frame["selected"]
            ]
            self.assertEqual(selected, ["B.CR3", "C.CR3"])
            csv_text = (output / "manifest.csv").read_text(encoding="utf-8-sig")
            self.assertIn("B.CR3,", csv_text.replace("\n", ","))

    def test_anchor_file_and_latest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "burst"
            folder.mkdir()
            sources = self._make_burst(folder)
            output = base / "byfile"
            with quiet():
                result = r5_preshot.main(
                    [
                        "pick",
                        str(folder),
                        "--anchor-file",
                        "C.CR3",
                        "--before",
                        "0.11",
                        "--out",
                        str(output),
                        "--no-verify",
                    ]
                )
            self.assertEqual(result, 0)
            self.assertEqual(
                sorted(path.name for path in output.glob("*.CR3")),
                ["B.CR3", "C.CR3"],
            )

            output2 = base / "latest"
            with quiet():
                result = r5_preshot.main(
                    [
                        "pick",
                        str(folder),
                        "--latest",
                        "--before",
                        "0.11",
                        "--out",
                        str(output2),
                        "--no-verify",
                    ]
                )
            self.assertEqual(result, 0)
            self.assertEqual(
                sorted(path.name for path in output2.glob("*.CR3")),
                ["C.CR3", "D.CR3"],
            )
            self.assertTrue(all(path.exists() for path in sources))

    def test_empty_window_explains_no_pre_roll(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "burst"
            folder.mkdir()
            self._make_burst(folder)
            with quiet():
                result = r5_preshot.main(
                    [
                        "pick",
                        str(folder),
                        "--anchor",
                        "2026-12-30 13:41:09.00",
                        "--before",
                        "0.5",
                        "--out",
                        str(base / "none"),
                        "--no-verify",
                    ]
                )
            # The anchor frame itself is always inside the window, so this
            # selects the first frame. Use a target just before the burst for
            # the truly empty case.
            self.assertEqual(result, 0)
            with quiet():
                result = r5_preshot.main(
                    [
                        "pick",
                        str(folder),
                        "--anchor",
                        "2026-12-30 13:41:08.00",
                        "--before",
                        "0.5",
                        "--out",
                        str(base / "none2"),
                        "--no-verify",
                    ]
                )
            self.assertEqual(result, 3)

    def test_existing_output_refuses_without_overwrite(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "burst"
            folder.mkdir()
            self._make_burst(folder)
            output = base / "selected"
            args = [
                "pick",
                str(folder),
                "--anchor",
                "2026-12-30 13:41:09.20",
                "--before",
                "0.15",
                "--out",
                str(output),
                "--no-verify",
            ]
            with quiet():
                self.assertEqual(r5_preshot.main(args), 0)
                second = r5_preshot.main(args)
                third = r5_preshot.main(args + ["--overwrite"])
            self.assertEqual(second, 4)
            self.assertEqual(third, 0)

    def test_output_cannot_be_input_ancestor(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "burst"
            folder.mkdir()
            self._make_burst(folder)
            with quiet():
                result = r5_preshot.main(
                    [
                        "pick",
                        str(folder),
                        "--latest",
                        "--out",
                        str(base),
                        "--no-verify",
                    ]
                )
            self.assertEqual(result, 1)

    def test_output_inside_input_is_skipped_on_later_runs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "burst"
            folder.mkdir()
            self._make_burst(folder)
            output = folder / "selected"
            args = [
                "pick",
                str(folder),
                "--anchor-file",
                "C.CR3",
                "--before",
                "0.15",
                "--out",
                str(output),
                "--no-verify",
            ]
            with quiet():
                self.assertEqual(r5_preshot.main(args), 0)
                self.assertEqual(r5_preshot.main(args + ["--overwrite"]), 0)
            manifest = json.loads(
                (output / "manifest.json").read_text(encoding="utf-8")
            )
            # The two CR3 files copied into selected/ must not be rescanned as
            # new source frames when the output folder lives below the input.
            self.assertEqual(manifest["scanned"], 4)
            self.assertEqual(manifest["selected"], 2)

    def test_list_json(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "burst"
            folder.mkdir()
            self._make_burst(folder)
            with quiet():
                result = r5_preshot.main(["list", str(folder), "--json"])
            self.assertEqual(result, 0)
            # Capture the outer context's stdout using a fresh invocation.
            buffer = io.StringIO()
            with contextlib.redirect_stdout(buffer):
                r5_preshot.main(["list", str(folder), "--json"])
            payload = json.loads(buffer.getvalue())
            self.assertEqual(payload["scanned"], 4)
            self.assertEqual(
                [frame["capture_time_camera_local"] for frame in payload["frames"]],
                [
                    "2026-12-30 13:41:09.000",
                    "2026-12-30 13:41:09.100",
                    "2026-12-30 13:41:09.200",
                    "2026-12-30 13:41:09.300",
                ],
            )


class PreShootTests(unittest.TestCase):
    def _make_sequence(self, folder: Path) -> None:
        for number, fraction in zip(range(100, 109), range(0, 45, 5)):
            path = folder / f"5A7A{number:04d}.CR3"
            path.write_bytes(
                make_cr3(make_tiff("2026:12:30 13:41:09", f"{fraction:02d}"))
            )
        # Neighbouring files with the same prefix must never be selected.
        (folder / "5A7A0099.CR3").write_bytes(
            make_cr3(make_tiff("2026:12:30 13:41:09", "00"))
        )
        (folder / "5A7A0109.CR3").write_bytes(
            make_cr3(make_tiff("2026:12:30 13:41:09", "45"))
        )
        # A different Canon file prefix is not part of this sequence either.
        (folder / "ABCD0105.CR3").write_bytes(
            make_cr3(make_tiff("2026:12:30 13:41:09", "22"))
        )

    def _write_marker(self, folder: Path, anchor: int = 105) -> None:
        (folder / "R5PRE_0001.TXT").write_text(
            "\n".join(
                [
                    "R5PRESHOT1",
                    "version=1",
                    "prefix=5A7A",
                    "start=100",
                    f"anchor={anchor}",
                    "end=108",
                    "base_shots=1000",
                    f"anchor_shots={1000 + anchor - 100}",
                    "end_shots=1008",
                    "",
                ]
            ),
            encoding="ascii",
        )

    def test_marker_selects_before_and_all_after(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "DCIM" / "103CANON"
            folder.mkdir(parents=True)
            self._make_sequence(folder)
            self._write_marker(folder)
            output = base / "selected"
            with quiet():
                result = r5_preshot.main(
                    [
                        "preshoot",
                        str(base),
                        "--before",
                        "0.15",
                        "--out",
                        str(output),
                    ]
                )
            self.assertEqual(result, 0)
            selected = sorted(path.name for path in output.glob("*.CR3"))
            self.assertEqual(
                selected,
                [f"5A7A{number:04d}.CR3" for number in range(102, 109)],
            )
            self.assertTrue((folder / "5A7A0099.CR3").exists())
            self.assertTrue((folder / "5A7A0109.CR3").exists())
            self.assertTrue((folder / "ABCD0105.CR3").exists())
            manifest = json.loads(
                (output / "manifest.json").read_text(encoding="utf-8")
            )
            self.assertEqual(manifest["scanned"], 9)
            self.assertEqual(manifest["selected"], 7)
            self.assertEqual(manifest["preshoot"]["anchor"], 105)
            self.assertTrue(manifest["preshoot"]["all_frames_after"])

    def test_marker_can_limit_after_window(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "DCIM" / "103CANON"
            folder.mkdir(parents=True)
            self._make_sequence(folder)
            self._write_marker(folder)
            output = base / "limited"
            with quiet():
                result = r5_preshot.main(
                    [
                        "preshoot",
                        str(folder),
                        "--before",
                        "0.15",
                        "--after",
                        "0.05",
                        "--out",
                        str(output),
                    ]
                )
            self.assertEqual(result, 0)
            self.assertEqual(
                sorted(path.name for path in output.glob("*.CR3")),
                [f"5A7A{number:04d}.CR3" for number in range(102, 107)],
            )

    def test_missing_anchor_refuses_silent_fallback(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            folder = base / "DCIM" / "103CANON"
            folder.mkdir(parents=True)
            self._make_sequence(folder)
            (folder / "5A7A0107.CR3").unlink()
            self._write_marker(folder, anchor=107)
            with quiet():
                result = r5_preshot.main(
                    [
                        "preshoot",
                        str(folder),
                        "--out",
                        str(base / "missing-anchor"),
                    ]
                )
            self.assertEqual(result, 1)
            self.assertFalse((base / "missing-anchor").exists())

    def test_legacy_non_numeric_optional_fields_are_ignored(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            base = Path(tmp)
            marker = base / "R5PRE_0001.TXT"
            marker.write_text(
                "\n".join(
                    [
                        "R5PRESHOT1",
                        "version=1",
                        "prefix=5A7A",
                        "start=100",
                        "anchor=105",
                        "end=108",
                        "base_shots=u",
                        "anchor_shots=u",
                        "end_shots=u",
                        "",
                    ]
                ),
                encoding="ascii",
            )
            parsed = r5_preshot.parse_marker(marker)
            self.assertIsNone(parsed.base_shots)
            self.assertIsNone(parsed.anchor_shots)
            self.assertIsNone(parsed.end_shots)
            self.assertEqual(parsed.anchor, 105)


if __name__ == "__main__":
    unittest.main(verbosity=2)
