#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
R5 PreShot (host-side pre-shoot selector)

Reads Canon EOS R5 CR3/JPEG capture times and copies a useful window into a
separate output folder.  Two workflows are supported:

* pick: trim an existing burst around a chosen moment;
* preshoot: read an R5PRE_NNNN.TXT marker written by the R5_PRESHOOT camera
  firmware and copy the marked sequence (about 0.5 s before the full press
  plus all frames after it).

This tool never deletes, renames or edits the source files.  The camera-side
pre-shoot is card-based: Canon writes every burst frame to the card, and the
camera firmware deletes only the frames from an attempt that never received
a full-press marker.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
import re
import shutil
import struct
import sys
from dataclasses import dataclass
from datetime import datetime, timedelta
from pathlib import Path
from typing import BinaryIO, Iterator, Optional


TOOL_NAME = "R5 PreShot (host-side pre-shoot selector)"
TOOL_VERSION = "0.2.1"

# Windows terminals are not all UTF-8 by default. Keep the tool's Chinese
# messages readable without requiring the user to change the system locale.
for _stream in (sys.stdout, sys.stderr):
    if hasattr(_stream, "reconfigure"):
        try:
            _stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, OSError):
            pass

IMAGE_SUFFIXES = {".cr3", ".jpg", ".jpeg"}
CR3_UUID = bytes.fromhex("85c0b687820f11e08111f4ce462b6a48")

# TIFF field type sizes. The tags used here are ASCII, LONG and perhaps
# UNDEFINED, but keeping the common types makes the reader tolerant.
TIFF_TYPE_SIZES = {
    1: 1,
    2: 1,
    3: 2,
    4: 4,
    5: 8,
    6: 1,
    7: 1,
    8: 2,
    9: 4,
    10: 8,
    11: 4,
    12: 8,
    13: 4,
}


class MetadataError(Exception):
    """Raised when a file does not contain the expected Canon time metadata."""


class MarkerError(ValueError):
    """Raised when an R5 pre-shoot marker is missing or malformed."""


@dataclass(frozen=True)
class CaptureTime:
    taken: datetime
    subsec_digits: int
    source: str

    @property
    def resolution_ms(self) -> float:
        if self.subsec_digits <= 0:
            return 1000.0
        return 1000.0 / (10 ** self.subsec_digits)


@dataclass(frozen=True)
class Frame:
    path: Path
    rel: Path
    kind: str
    taken: datetime
    subsec_digits: int
    resolution_ms: float
    time_source: str
    size: int


@dataclass(frozen=True)
class PreShootMarker:
    path: Path
    version: int
    prefix: str
    start: int
    anchor: int
    end: int
    base_shots: Optional[int] = None
    anchor_shots: Optional[int] = None
    end_shots: Optional[int] = None


@dataclass(frozen=True)
class Box:
    kind: bytes
    start: int
    size: int
    header_size: int
    payload_start: int
    payload_size: int


@dataclass(frozen=True)
class TiffEntry:
    type: int
    count: int
    field: bytes
    field_offset: int


# ---------------------------------------------------------------------------
# TIFF / EXIF metadata
# ---------------------------------------------------------------------------


def _need(data: bytes, offset: int, size: int, what: str) -> None:
    if offset < 0 or size < 0 or offset + size > len(data):
        raise MetadataError(f"truncated {what}")


def _unpack(fmt: str, data: bytes, offset: int, what: str):
    size = struct.calcsize(fmt)
    _need(data, offset, size, what)
    return struct.unpack_from(fmt, data, offset)[0]


def _read_ifd(
    byte_order: str, data: bytes, offset: int
) -> tuple[dict[int, TiffEntry], Optional[int]]:
    count = _unpack(byte_order + "H", data, offset, "IFD entry count")
    pos = offset + 2
    if count > 4096:
        raise MetadataError(f"unreasonable IFD entry count {count}")
    if pos + count * 12 + 4 > len(data):
        raise MetadataError("truncated IFD")

    entries: dict[int, TiffEntry] = {}
    for _ in range(count):
        tag, field_type, field_count = struct.unpack_from(
            byte_order + "HHI", data, pos
        )
        entries[tag] = TiffEntry(
            type=field_type,
            count=field_count,
            field=data[pos + 8 : pos + 12],
            field_offset=pos + 8,
        )
        pos += 12
    next_offset = struct.unpack_from(byte_order + "I", data, pos)[0]
    return entries, (next_offset or None)


def _entry_bytes(byte_order: str, data: bytes, entry: TiffEntry) -> bytes:
    unit = TIFF_TYPE_SIZES.get(entry.type)
    if unit is None:
        raise MetadataError(f"unsupported TIFF field type {entry.type}")
    total = unit * entry.count
    if total <= 4:
        return entry.field[:total]
    value_offset = struct.unpack(byte_order + "I", entry.field)[0]
    _need(data, value_offset, total, "TIFF field data")
    return data[value_offset : value_offset + total]


def _entry_ascii(
    byte_order: str, data: bytes, entries: dict[int, TiffEntry], tag: int
) -> Optional[str]:
    entry = entries.get(tag)
    if entry is None:
        return None
    if entry.type != 2:
        return None
    raw = _entry_bytes(byte_order, data, entry)
    text = raw.split(b"\x00", 1)[0].decode("ascii", errors="replace").strip()
    return text or None


def _entry_uint(
    byte_order: str, data: bytes, entries: dict[int, TiffEntry], tag: int
) -> Optional[int]:
    entry = entries.get(tag)
    if entry is None:
        return None
    raw = _entry_bytes(byte_order, data, entry)
    if len(raw) == 2:
        return struct.unpack(byte_order + "H", raw)[0]
    if len(raw) == 4:
        return struct.unpack(byte_order + "I", raw)[0]
    return None


def _parse_exif_datetime(data: bytes) -> CaptureTime:
    """Parse an EXIF TIFF block and return DateTimeOriginal + SubSecTimeOriginal."""
    if len(data) < 8:
        raise MetadataError("TIFF block is too short")
    if data[:2] == b"II":
        byte_order = "<"
    elif data[:2] == b"MM":
        byte_order = ">"
    else:
        raise MetadataError("unknown TIFF byte order")
    magic = _unpack(byte_order + "H", data, 2, "TIFF magic")
    if magic != 42:
        raise MetadataError(f"not a TIFF block (magic {magic})")

    ifd0_offset = _unpack(byte_order + "I", data, 4, "IFD0 offset")
    ifd0, _ = _read_ifd(byte_order, data, ifd0_offset)

    exif_offset = _entry_uint(byte_order, data, ifd0, 0x8769)
    exif: dict[int, TiffEntry] = {}
    if exif_offset:
        exif, _ = _read_ifd(byte_order, data, exif_offset)

    date_text = None
    for tag in (0x9003, 0x9004):  # DateTimeOriginal, DateTimeDigitized
        date_text = _entry_ascii(byte_order, data, exif, tag)
        if date_text is None:
            date_text = _entry_ascii(byte_order, data, ifd0, tag)
        if date_text:
            break
    if not date_text:
        raise MetadataError("no DateTimeOriginal in TIFF/EXIF data")

    try:
        taken = datetime.strptime(date_text, "%Y:%m:%d %H:%M:%S")
    except ValueError as exc:
        raise MetadataError(f"unreadable EXIF date {date_text!r}") from exc

    # SubSecTimeOriginal is an ASCII decimal fraction. Canon writes two digits
    # (e.g. "77" = 0.77 s), so the number of digits determines resolution.
    subsec_text = None
    for tag in (0x9291, 0x9290):  # SubSecTimeOriginal, SubSecTime
        subsec_text = _entry_ascii(byte_order, data, exif, tag)
        if subsec_text is None:
            subsec_text = _entry_ascii(byte_order, data, ifd0, tag)
        if subsec_text:
            break

    digits = 0
    if subsec_text:
        only_digits = "".join(ch for ch in subsec_text if ch.isdigit())
        if only_digits:
            digits = min(len(only_digits), 6)
            fraction = int(only_digits[:digits]) / (10 ** digits)
            taken = taken.replace(microsecond=int(round(fraction * 1_000_000)))

    return CaptureTime(
        taken=taken,
        subsec_digits=digits,
        source=(
            "DateTimeOriginal"
            + (f" + SubSecTimeOriginal ({digits} digits)" if digits else "")
        ),
    )


# ---------------------------------------------------------------------------
# ISO BMFF / CR3
# ---------------------------------------------------------------------------


def _box_from_buffer(data: bytes, position: int, end: int) -> Box:
    _need(data, position, 8, "box header")
    size, kind = struct.unpack_from(">I4s", data, position)
    header_size = 8
    if size == 1:
        size = _unpack(">Q", data, position + 8, "large box size")
        header_size = 16
    elif size == 0:
        size = end - position
    if size < header_size:
        raise MetadataError("invalid ISO BMFF box size")
    if position + size > end:
        raise MetadataError("ISO BMFF box runs past its parent")
    if kind == b"uuid":
        header_size += 16
        if size < header_size:
            raise MetadataError("invalid uuid box")
    return Box(
        kind=kind,
        start=position,
        size=size,
        header_size=header_size,
        payload_start=position + header_size,
        payload_size=size - header_size,
    )


def _iter_boxes_buffer(
    data: bytes, start: int = 0, end: Optional[int] = None
) -> Iterator[Box]:
    if end is None:
        end = len(data)
    position = start
    while position + 8 <= end:
        box = _box_from_buffer(data, position, end)
        yield box
        if box.size <= 0:
            break
        position += box.size


def _iter_boxes_file(file_obj: BinaryIO, file_size: int) -> Iterator[Box]:
    position = 0
    while position + 8 <= file_size:
        file_obj.seek(position)
        header = file_obj.read(8)
        if len(header) != 8:
            return
        size, kind = struct.unpack(">I4s", header)
        header_size = 8
        if size == 1:
            extra = file_obj.read(8)
            if len(extra) != 8:
                return
            size = struct.unpack(">Q", extra)[0]
            header_size = 16
        elif size == 0:
            size = file_size - position
        if size < header_size or position + size > file_size:
            return
        if kind == b"uuid":
            header_size += 16
            if size < header_size:
                return
        yield Box(
            kind=kind,
            start=position,
            size=size,
            header_size=header_size,
            payload_start=position + header_size,
            payload_size=size - header_size,
        )
        position += size


def _parse_cr3(path: Path) -> CaptureTime:
    with path.open("rb") as file_obj:
        file_obj.seek(0, os.SEEK_END)
        file_size = file_obj.tell()
        if file_size < 32:
            raise MetadataError("CR3 file is too small")

        top_boxes = list(_iter_boxes_file(file_obj, file_size))
        if not top_boxes or top_boxes[0].kind != b"ftyp":
            raise MetadataError("not an ISO BMFF file (no ftyp box)")

        moov = None
        for box in top_boxes:
            if box.kind == b"moov":
                file_obj.seek(box.payload_start)
                moov = file_obj.read(box.payload_size)
                break
        if moov is None:
            raise MetadataError("CR3 has no moov box")

    # The Canon metadata is in a moov/uuid box (85c0b687...). Inside it,
    # CMT1 is IFD0, CMT2 is ExifIFD, CMT3 is the Canon MakerNote and CMT4 is
    # GPS. CMT2 is itself a TIFF block and carries DateTimeOriginal.
    for outer in _iter_boxes_buffer(moov):
        if outer.kind != b"uuid":
            continue
        # For a uuid box, payload_start already points past the 16-byte user
        # type; the children begin there.
        if outer.payload_start < 16:
            continue
        uuid = moov[outer.payload_start - 16 : outer.payload_start]
        if uuid != CR3_UUID:
            continue
        for child in _iter_boxes_buffer(
            moov, outer.payload_start, outer.start + outer.size
        ):
            if child.kind == b"CMT2":
                payload = moov[
                    child.payload_start : child.payload_start + child.payload_size
                ]
                if payload.startswith((b"II*\x00", b"MM\x00*")):
                    return _parse_exif_datetime(payload)
                raise MetadataError("CMT2 is not a TIFF block")
    raise MetadataError("no CMT2 time metadata in CR3")


# ---------------------------------------------------------------------------
# JPEG
# ---------------------------------------------------------------------------


def _parse_jpeg(path: Path) -> CaptureTime:
    with path.open("rb") as file_obj:
        if file_obj.read(2) != b"\xff\xd8":
            raise MetadataError("not a JPEG file (missing SOI)")
        file_obj.seek(2)
        while True:
            byte = file_obj.read(1)
            if not byte:
                break
            if byte != b"\xff":
                continue
            marker = file_obj.read(1)
            while marker == b"\xff":
                marker = file_obj.read(1)
            if not marker:
                break
            code = marker[0]
            if code in (0xD8, 0xD9) or 0xD0 <= code <= 0xD7:
                continue
            if code == 0xDA:  # start of scan; metadata segments are behind us
                break
            length_bytes = file_obj.read(2)
            if len(length_bytes) != 2:
                break
            segment_length = struct.unpack(">H", length_bytes)[0]
            if segment_length < 2:
                raise MetadataError("invalid JPEG segment length")
            body = file_obj.read(segment_length - 2)
            if code == 0xE1 and body.startswith(b"Exif\x00\x00"):
                return _parse_exif_datetime(body[6:])
    raise MetadataError("no APP1 Exif block in JPEG")


def read_capture_time(path: Path) -> CaptureTime:
    suffix = path.suffix.lower()
    if suffix == ".cr3":
        return _parse_cr3(path)
    if suffix in (".jpg", ".jpeg"):
        return _parse_jpeg(path)
    raise MetadataError(f"unsupported image type {suffix!r}")


# ---------------------------------------------------------------------------
# Scanning and selection
# ---------------------------------------------------------------------------


def _path_is_within(path: Path, parent: Path) -> bool:
    try:
        path.resolve().relative_to(parent.resolve())
        return True
    except ValueError:
        return False


def scan_folder(
    folder: Path,
    recursive: bool = True,
    skip_output: Optional[Path] = None,
) -> tuple[list[Frame], list[str]]:
    frames: list[Frame] = []
    warnings: list[str] = []
    iterator = folder.rglob("*") if recursive else folder.iterdir()
    for path in sorted(iterator, key=lambda item: str(item).lower()):
        if not path.is_file():
            continue
        if path.suffix.lower() not in IMAGE_SUFFIXES:
            continue
        if skip_output is not None and _path_is_within(path, skip_output):
            continue
        if any(part.lower() == "system volume information" for part in path.parts):
            continue
        try:
            capture = read_capture_time(path)
        except (MetadataError, OSError, ValueError) as exc:
            warnings.append(f"{path.relative_to(folder)}: {exc}")
            continue
        frames.append(
            Frame(
                path=path.resolve(),
                rel=path.relative_to(folder),
                kind=path.suffix.lower().lstrip(".").upper(),
                taken=capture.taken,
                subsec_digits=capture.subsec_digits,
                resolution_ms=capture.resolution_ms,
                time_source=capture.source,
                size=path.stat().st_size,
            )
        )
    frames.sort(key=lambda item: (item.taken, item.kind, str(item.rel).lower()))
    return frames, warnings


def parse_marker(path: Path) -> PreShootMarker:
    """Parse an R5PRE_NNNN.TXT file written by the camera pre-shoot firmware."""
    try:
        text = path.read_text(encoding="utf-8-sig")
    except OSError as exc:
        raise MarkerError(f"无法读取标记文件：{path}") from exc
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    if not lines or lines[0] != "R5PRESHOT1":
        raise MarkerError(f"{path.name}: 不是 R5PRESHOT1 标记文件")

    fields: dict[str, str] = {}
    for line in lines[1:]:
        if "=" not in line:
            raise MarkerError(f"{path.name}: 无法解析标记行 {line!r}")
        key, value = line.split("=", 1)
        key = key.strip()
        if key in fields:
            raise MarkerError(f"{path.name}: 重复字段 {key!r}")
        fields[key] = value.strip()

    def required_int(name: str, minimum: int, maximum: int) -> int:
        if name not in fields:
            raise MarkerError(f"{path.name}: 缺少字段 {name}")
        try:
            value = int(fields[name])
        except ValueError as exc:
            raise MarkerError(f"{path.name}: {name} 不是整数") from exc
        if not minimum <= value <= maximum:
            raise MarkerError(
                f"{path.name}: {name}={value} 超出范围 {minimum}..{maximum}"
            )
        return value

    def optional_int(name: str) -> Optional[int]:
        if name not in fields:
            return None
        try:
            value = int(fields[name])
        except ValueError:
            # These are diagnostic fields only (the selection uses start,
            # anchor, end and prefix).  Ignore a non-numeric value rather than
            # rejecting an otherwise usable marker, including markers written
            # by the first camera build where "%u" was printed literally.
            return None
        if value < 0:
            return None
        return value

    version = required_int("version", 1, 1)
    prefix = fields.get("prefix", "")
    if not re.fullmatch(r"[A-Za-z0-9_]{1,7}", prefix):
        raise MarkerError(f"{path.name}: prefix={prefix!r} 不合法")
    start = required_int("start", 1, 9999)
    anchor = required_int("anchor", 1, 9999)
    end = required_int("end", 1, 9999)
    if not (start <= anchor <= end):
        raise MarkerError(
            f"{path.name}: 文件号必须满足 start <= anchor <= end"
        )
    if end < start:
        raise MarkerError(f"{path.name}: end 小于 start")

    return PreShootMarker(
        path=path.resolve(),
        version=version,
        prefix=prefix,
        start=start,
        anchor=anchor,
        end=end,
        base_shots=optional_int("base_shots"),
        anchor_shots=optional_int("anchor_shots"),
        end_shots=optional_int("end_shots"),
    )


def find_marker_files(folder: Path, recursive: bool) -> list[Path]:
    iterator = folder.rglob("R5PRE_*.TXT") if recursive else folder.glob("R5PRE_*.TXT")
    return sorted(
        (path for path in iterator if path.is_file()),
        key=lambda path: (path.stat().st_mtime, path.name.lower()),
    )


def resolve_marker(folder: Path, marker_arg: Optional[str], recursive: bool) -> Path:
    if marker_arg:
        candidate = Path(marker_arg).expanduser()
        candidates = [candidate]
        if not candidate.is_absolute():
            candidates.append(folder / candidate)
        for option in candidates:
            if option.is_file():
                return option.resolve()
        raise MarkerError(f"找不到标记文件：{marker_arg}")

    markers = find_marker_files(folder, recursive)
    if not markers:
        raise MarkerError(
            "没有找到 R5PRE_*.TXT。请确认文件夹里有相机生成的标记文件，"
            "并确认尝试使用了 --marker。"
        )
    return markers[-1]


def parse_anchor(value: str) -> datetime:
    text = value.strip()
    # Accept the EXIF style "2026:12:30 13:41:09.77" as well as ISO style
    # "2026-12-30 13:41:09.77" and "2026-12-30T13:41:09.77".
    match = re.match(r"^(\d{4}):(\d{2}):(\d{2})(.*)$", text)
    if match:
        text = f"{match.group(1)}-{match.group(2)}-{match.group(3)}{match.group(4)}"
    try:
        parsed = datetime.fromisoformat(text)
    except ValueError as exc:
        raise ValueError(
            "无法解析目标时刻；请使用相机本地时间，例如 "
            "\"2026-12-30 13:41:09.77\" 或 \"2026:12:30 13:41:09.77\""
        ) from exc
    if parsed.tzinfo is not None:
        raise ValueError("目标时刻请使用不带时区的相机本地时间")
    return parsed


def resolve_anchor(
    args: argparse.Namespace, frames: list[Frame], folder: Path
) -> tuple[datetime, str]:
    if args.anchor:
        return parse_anchor(args.anchor), "命令行 --anchor"
    if args.anchor_file:
        path = Path(args.anchor_file)
        candidates = [path]
        if not path.is_absolute():
            candidates.append(folder / path)
        for candidate in candidates:
            if candidate.is_file():
                return read_capture_time(candidate).taken, f"--anchor-file {candidate}"
        raise FileNotFoundError(f"找不到作为锚点的文件：{args.anchor_file}")
    if args.latest:
        if not frames:
            raise ValueError("目录中没有可读取拍摄时间的 CR3/JPG")
        return frames[-1].taken, f"最后一帧 {frames[-1].rel}"
    raise ValueError("需要 --anchor、--anchor-file 或 --latest 之一")


def _fmt_dt(value: datetime) -> str:
    return value.strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]


def _fmt_size(size: int) -> str:
    return f"{size / (1024 * 1024):.1f} MB"


def _print_frames(
    frames: list[Frame], anchor: Optional[datetime] = None, selected_indexes=None
) -> None:
    if selected_indexes is None:
        selected_indexes = set()
    if anchor is None:
        print("序号  拍摄时间（相机本地）        间隔      类型 大小      文件")
        previous = None
        for index, frame in enumerate(frames, 1):
            gap = (
                f"{(frame.taken - previous).total_seconds():+8.3f}s"
                if previous is not None
                else "        -"
            )
            mark = "*" if index in selected_indexes else " "
            print(
                f"{index:>4}{mark} {_fmt_dt(frame.taken)}  {gap}  "
                f"{frame.kind:<4} {_fmt_size(frame.size):>9}  {frame.rel}"
            )
            previous = frame.taken
    else:
        print("序号  相对目标时刻      类型 大小      文件")
        for index, frame in enumerate(frames, 1):
            if index not in selected_indexes:
                continue
            offset = (frame.taken - anchor).total_seconds()
            print(
                f"{index:>4}  {offset:+9.3f}s  {frame.kind:<4} "
                f"{_fmt_size(frame.size):>9}  {frame.rel}"
            )


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as file_obj:
        while True:
            chunk = file_obj.read(1024 * 1024)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def write_manifests(
    output: Path,
    folder: Path,
    frames: list[Frame],
    selected: set[Path],
    anchor: datetime,
    anchor_source: str,
    before: float,
    after: float,
    warnings: list[str],
    preshoot: Optional[dict] = None,
) -> None:
    csv_path = output / "manifest.csv"
    with csv_path.open("w", encoding="utf-8-sig", newline="") as csv_file:
        writer = csv.writer(csv_file)
        writer.writerow(
            [
                "seq",
                "selected",
                "capture_time_camera_local",
                "offset_from_anchor_s",
                "time_resolution_ms",
                "type",
                "size_bytes",
                "relative_file",
            ]
        )
        for index, frame in enumerate(frames, 1):
            writer.writerow(
                [
                    index,
                    "yes" if frame.path in selected else "no",
                    _fmt_dt(frame.taken),
                    f"{(frame.taken - anchor).total_seconds():.6f}",
                    f"{frame.resolution_ms:.3f}",
                    frame.kind,
                    frame.size,
                    str(frame.rel),
                ]
            )

    json_path = output / "manifest.json"
    payload = {
        "tool": TOOL_NAME,
        "version": TOOL_VERSION,
        "input_folder": str(folder),
        "output_folder": str(output),
        "anchor_time_camera_local": _fmt_dt(anchor),
        "anchor_source": anchor_source,
        "window_before_seconds": before,
        "window_after_seconds": after,
        "scanned": len(frames),
        "selected": len(selected),
        "warnings": warnings,
        "frames": [
            {
                "seq": index,
                "selected": frame.path in selected,
                "capture_time_camera_local": _fmt_dt(frame.taken),
                "offset_from_anchor_s": round(
                    (frame.taken - anchor).total_seconds(), 6
                ),
                "time_resolution_ms": frame.resolution_ms,
                "time_source": frame.time_source,
                "type": frame.kind,
                "size_bytes": frame.size,
                "relative_file": str(frame.rel),
            }
            for index, frame in enumerate(frames, 1)
        ],
    }
    if preshoot is not None:
        payload["preshoot"] = preshoot
    json_path.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )


# ---------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------


def _add_scan_arguments(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("folder", help="包含连拍 CR3/JPG 的文件夹")
    parser.add_argument(
        "--no-recursive",
        action="store_true",
        help="只扫描该文件夹本身，不进入子文件夹（默认递归）",
    )


def make_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="r5_preshot.py",
        description="R5 预拍摄主机端：按相机 R5PRE 标记或指定时刻选出 CR3/JPG，只复制，不删除。",
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    list_parser = subparsers.add_parser("list", help="列出可读取到的拍摄时间")
    _add_scan_arguments(list_parser)
    list_parser.add_argument("--json", action="store_true", help="以 JSON 输出")

    pick_parser = subparsers.add_parser("pick", help="选出窗口内的帧并复制到输出目录")
    _add_scan_arguments(pick_parser)
    anchor_group = pick_parser.add_mutually_exclusive_group(required=True)
    anchor_group.add_argument(
        "--anchor",
        help="目标时刻（相机本地时间），例如 \"2026-12-30 13:41:09.77\"",
    )
    anchor_group.add_argument(
        "--anchor-file", help="用这张照片的拍摄时间作为目标时刻（文件名或完整路径）"
    )
    anchor_group.add_argument(
        "--latest", action="store_true", help="用目录中最后一帧作为目标时刻"
    )
    pick_parser.add_argument(
        "--before", type=float, default=0.5, help="目标时刻前保留多少秒（默认 0.5）"
    )
    pick_parser.add_argument(
        "--after", type=float, default=0.0, help="目标时刻后保留多少秒（默认 0）"
    )
    pick_parser.add_argument("--out", required=True, help="输出文件夹")
    pick_parser.add_argument(
        "--dry-run", action="store_true", help="只打印选中结果，不复制任何文件"
    )
    pick_parser.add_argument(
        "--overwrite", action="store_true", help="允许覆盖输出目录中同名文件"
    )
    pick_parser.add_argument(
        "--no-verify", action="store_true", help="复制后不做 SHA-256 校验"
    )

    preshoot_parser = subparsers.add_parser(
        "preshoot",
        help="读取相机 R5PRE_*.TXT 标记，复制标记前约 0.5s 和之后的整段序列",
    )
    _add_scan_arguments(preshoot_parser)
    preshoot_parser.add_argument(
        "--marker",
        help="指定标记文件（文件名或路径）；省略时在文件夹中选最新的 R5PRE_*.TXT",
    )
    preshoot_parser.add_argument(
        "--before", type=float, default=0.5, help="锚点帧前保留多少秒（默认 0.5）"
    )
    preshoot_parser.add_argument(
        "--after",
        type=float,
        default=None,
        help="锚点后最多保留多少秒；省略则包含标记序列内锚点之后的全部帧",
    )
    preshoot_parser.add_argument("--out", required=True, help="输出文件夹")
    preshoot_parser.add_argument(
        "--dry-run", action="store_true", help="只打印选中结果，不复制任何文件"
    )
    preshoot_parser.add_argument(
        "--overwrite", action="store_true", help="允许覆盖输出目录中同名文件"
    )
    preshoot_parser.add_argument(
        "--no-verify", action="store_true", help="复制后不做 SHA-256 校验"
    )

    return parser


def _output_conflicts(
    selected_frames: list[Frame], output: Path, overwrite: bool
) -> list[Path]:
    conflicts: list[Path] = []
    for frame in selected_frames:
        destination = output / frame.rel
        if destination.exists() and not overwrite:
            conflicts.append(destination)
    for manifest_name in ("manifest.csv", "manifest.json"):
        manifest_path = output / manifest_name
        if manifest_path.exists() and not overwrite:
            conflicts.append(manifest_path)
    return conflicts


def _select_and_copy(args: argparse.Namespace) -> int:
    if args.before < 0 or args.after < 0:
        raise ValueError("--before 与 --after 不能为负数")

    folder = Path(args.folder).expanduser()
    if not folder.is_dir():
        raise FileNotFoundError(f"输入文件夹不存在：{folder}")
    folder = folder.resolve()
    output = Path(args.out).expanduser().resolve()
    if output == folder:
        raise ValueError("输出文件夹不能与输入文件夹相同")
    if _path_is_within(folder, output):
        raise ValueError("输入文件夹不能位于输出文件夹内部")
    if output.exists() and not output.is_dir():
        raise ValueError(f"输出路径不是文件夹：{output}")

    frames, warnings = scan_folder(
        folder, recursive=not args.no_recursive, skip_output=output
    )
    if not frames:
        print("没有找到可读取拍摄时间的 CR3/JPG。", file=sys.stderr)
        for warning in warnings:
            print(f"跳过：{warning}", file=sys.stderr)
        return 2

    anchor, anchor_source = resolve_anchor(args, frames, folder)
    window_start = anchor - timedelta(seconds=args.before)
    window_end = anchor + timedelta(seconds=args.after)
    # A tiny epsilon makes an exact boundary reproducible despite float
    # conversions from timedelta seconds.
    epsilon = timedelta(microseconds=1)
    selected_frames = [
        frame
        for frame in frames
        if window_start - epsilon <= frame.taken <= window_end + epsilon
    ]

    print(f"输入：{folder}")
    print(f"扫描：{len(frames)} 张；时间字段：DateTimeOriginal + SubSecTimeOriginal")
    print(f"目标时刻：{_fmt_dt(anchor)}（{anchor_source}）")
    print(
        f"窗口：{_fmt_dt(window_start)} ～ {_fmt_dt(window_end)}"
        f"（前 {args.before:.3f}s / 后 {args.after:.3f}s）"
    )
    print()
    if not selected_frames:
        print("窗口内没有帧。")
        print("提示：原生 R5 不会在半按快门时开始连拍。若连拍是在目标时刻才开始的，")
        print("该时刻之前不可能有已经写下的帧。请先确认连拍在目标时刻前已经开始。")
        return 3

    selected_paths = {frame.path for frame in selected_frames}
    selected_indexes = {
        index for index, frame in enumerate(frames, 1) if frame.path in selected_paths
    }
    _print_frames(frames, anchor=anchor, selected_indexes=selected_indexes)
    print()
    print(
        f"选中 {len(selected_frames)} / {len(frames)} 张；"
        f"共 {sum(frame.size for frame in selected_frames) / (1024 * 1024):.1f} MB"
    )
    print("输出：" + str(output))

    if args.dry_run:
        print("--dry-run：未创建输出文件夹，未复制文件。")
        return 0

    conflicts = _output_conflicts(selected_frames, output, args.overwrite)
    if conflicts:
        print("输出目录已有同名文件，已停止（源文件未被改动）：", file=sys.stderr)
        for conflict in conflicts[:20]:
            print(f"  {conflict}", file=sys.stderr)
        print("加 --overwrite 可覆盖这些输出文件。", file=sys.stderr)
        return 4

    output.mkdir(parents=True, exist_ok=True)
    for frame in selected_frames:
        destination = output / frame.rel
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(frame.path, destination)
        if not args.no_verify:
            if destination.stat().st_size != frame.size:
                raise RuntimeError(f"复制后大小不一致：{destination}")
            source_hash = _sha256(frame.path)
            destination_hash = _sha256(destination)
            if source_hash != destination_hash:
                raise RuntimeError(f"SHA-256 不一致：{destination}")

    write_manifests(
        output,
        folder,
        frames,
        selected_paths,
        anchor,
        anchor_source,
        args.before,
        args.after,
        warnings,
    )
    print("已完成：只复制了选中的帧和 manifest.csv / manifest.json；原文件未改动。")
    if warnings:
        print(f"注意：有 {len(warnings)} 个文件未能读取拍摄时间（详见 manifest.json）。")
    return 0


def _frame_file_number(frame: Frame, prefix: str) -> Optional[int]:
    stem = frame.path.stem
    if len(stem) != len(prefix) + 4:
        return None
    if stem[: len(prefix)].upper() != prefix.upper():
        return None
    tail = stem[len(prefix) :]
    if not tail.isdigit():
        return None
    return int(tail)


def _preshoot_command(args: argparse.Namespace) -> int:
    if args.before < 0 or (args.after is not None and args.after < 0):
        raise ValueError("--before / --after 不能为负数")

    folder = Path(args.folder).expanduser()
    if not folder.is_dir():
        raise FileNotFoundError(f"输入文件夹不存在：{folder}")
    folder = folder.resolve()
    output = Path(args.out).expanduser().resolve()
    if output.exists() and not output.is_dir():
        raise ValueError(f"输出路径不是文件夹：{output}")
    if output == folder:
        raise ValueError("输出文件夹不能与输入文件夹相同")
    if _path_is_within(folder, output):
        raise ValueError("输入文件夹不能位于输出文件夹内部")

    marker_path = resolve_marker(
        folder, args.marker, recursive=not args.no_recursive
    )
    marker = parse_marker(marker_path)
    sequence_folder = marker_path.parent
    if output == sequence_folder:
        raise ValueError("输出文件夹不能与连拍文件夹相同")

    frames, warnings = scan_folder(
        sequence_folder, recursive=False, skip_output=output
    )
    numbered: list[tuple[int, Frame]] = []
    for frame in frames:
        number = _frame_file_number(frame, marker.prefix)
        if number is not None and marker.start <= number <= marker.end:
            numbered.append((number, frame))
    if not numbered:
        raise MarkerError(
            f"标记 {marker.path.name} 指定的文件号范围 "
            f"{marker.prefix}{marker.start:04d}..{marker.end:04d} 在 "
            f"{sequence_folder} 中没有找到图像"
        )
    numbered.sort(key=lambda item: (item[1].taken, item[0], item[1].kind))
    sequence_frames = [frame for _, frame in numbered]

    anchor_frames = [frame for number, frame in numbered if number == marker.anchor]
    if not anchor_frames:
        raise MarkerError(
            f"锚点文件 {marker.prefix}{marker.anchor:04d} 不在 {sequence_folder} 中；"
            "请确认整个连拍文件夹已经复制过来"
        )
    kind_priority = {"CR3": 0, "JPG": 1, "JPEG": 2}
    anchor_frame = min(
        anchor_frames,
        key=lambda frame: (kind_priority.get(frame.kind, 99), str(frame.rel).lower()),
    )
    anchor_time = anchor_frame.taken
    window_start = anchor_time - timedelta(seconds=args.before)
    if args.after is None:
        last_time = max(frame.taken for frame in sequence_frames)
        window_end = max(anchor_time, last_time)
        after_value = max(0.0, (window_end - anchor_time).total_seconds())
    else:
        window_end = anchor_time + timedelta(seconds=args.after)
        after_value = args.after

    epsilon = timedelta(microseconds=1)
    selected_frames = [
        frame
        for frame in sequence_frames
        if window_start - epsilon <= frame.taken <= window_end + epsilon
    ]
    if not selected_frames:
        print("窗口内没有帧。", file=sys.stderr)
        return 3

    selected_paths = {frame.path for frame in selected_frames}
    selected_indexes = {
        index
        for index, frame in enumerate(sequence_frames, 1)
        if frame.path in selected_paths
    }
    print(f"标记文件：{marker_path}")
    print(
        f"序列：{marker.prefix}{marker.start:04d} ～ "
        f"{marker.prefix}{marker.end:04d}；锚点帧 "
        f"{marker.prefix}{marker.anchor:04d}"
    )
    print(
        f"锚点文件：{anchor_frame.rel}（{_fmt_dt(anchor_time)}）；"
        f"全按后帧：{'全部' if args.after is None else f'{args.after:.3f}s'}"
    )
    print(f"序列内图像：{len(sequence_frames)} 张")
    print(
        f"窗口：{_fmt_dt(window_start)} ～ {_fmt_dt(window_end)}"
        f"（前 {args.before:.3f}s / 后 {after_value:.3f}s）"
    )
    print()
    _print_frames(sequence_frames, anchor=anchor_time, selected_indexes=selected_indexes)
    print()
    print(
        f"选中 {len(selected_frames)} / {len(sequence_frames)} 张；"
        f"共 {sum(frame.size for frame in selected_frames) / (1024 * 1024):.1f} MB"
    )
    print("输出：" + str(output))

    if args.dry_run:
        print("--dry-run：未创建输出文件夹，未复制文件。")
        return 0

    conflicts = _output_conflicts(selected_frames, output, args.overwrite)
    if conflicts:
        print("输出目录已有同名文件，已停止（源文件未被改动）：", file=sys.stderr)
        for conflict in conflicts[:20]:
            print(f"  {conflict}", file=sys.stderr)
        print("加 --overwrite 可覆盖这些输出文件。", file=sys.stderr)
        return 4

    output.mkdir(parents=True, exist_ok=True)
    for frame in selected_frames:
        destination = output / frame.rel
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(frame.path, destination)
        if not args.no_verify:
            if destination.stat().st_size != frame.size:
                raise RuntimeError(f"复制后大小不一致：{destination}")
            if _sha256(frame.path) != _sha256(destination):
                raise RuntimeError(f"SHA-256 不一致：{destination}")

    preshoot_info = {
        "marker_file": str(marker_path),
        "marker_version": marker.version,
        "prefix": marker.prefix,
        "start": marker.start,
        "anchor": marker.anchor,
        "end": marker.end,
        "base_shots": marker.base_shots,
        "anchor_shots": marker.anchor_shots,
        "end_shots": marker.end_shots,
        "anchor_file": str(anchor_frame.rel),
        "anchor_time_camera_local": _fmt_dt(anchor_time),
        "all_frames_after": args.after is None,
    }
    write_manifests(
        output,
        sequence_folder,
        sequence_frames,
        selected_paths,
        anchor_time,
        f"{marker_path.name} 的锚点帧 {anchor_frame.rel}",
        args.before,
        after_value,
        warnings,
        preshoot=preshoot_info,
    )
    print(
        "已完成：按相机标记只复制了选中的帧和 manifest.csv / manifest.json；"
        "原文件未改动。"
    )
    if warnings:
        print(f"注意：有 {len(warnings)} 个文件未能读取拍摄时间（详见 manifest.json）。")
    return 0


def _list_command(args: argparse.Namespace) -> int:
    folder = Path(args.folder).expanduser()
    if not folder.is_dir():
        raise FileNotFoundError(f"输入文件夹不存在：{folder}")
    folder = folder.resolve()
    frames, warnings = scan_folder(folder, recursive=not args.no_recursive)
    if args.json:
        payload = {
            "tool": TOOL_NAME,
            "version": TOOL_VERSION,
            "input_folder": str(folder),
            "scanned": len(frames),
            "warnings": warnings,
            "frames": [
                {
                    "seq": index,
                    "capture_time_camera_local": _fmt_dt(frame.taken),
                    "time_resolution_ms": frame.resolution_ms,
                    "time_source": frame.time_source,
                    "type": frame.kind,
                    "size_bytes": frame.size,
                    "relative_file": str(frame.rel),
                }
                for index, frame in enumerate(frames, 1)
            ],
        }
        print(json.dumps(payload, ensure_ascii=False, indent=2))
    else:
        print(f"输入：{folder}")
        print(f"扫描到 {len(frames)} 张带拍摄时间的图像")
        print()
        _print_frames(frames)
        print()
        if frames:
            resolutions = sorted({round(frame.resolution_ms, 3) for frame in frames})
            print(
                "时间分辨率："
                + "、".join(f"{value:g} ms" for value in resolutions)
                + "（来自相机 EXIF SubSecTimeOriginal）"
            )
        print("提示：首帧若就是快门开始连拍时的帧，首帧之前不存在更早的帧。")
        if warnings:
            print(f"跳过 {len(warnings)} 个无法读取的文件：")
            for warning in warnings[:20]:
                print("  " + warning)
    return 0


def main(argv: Optional[list[str]] = None) -> int:
    parser = make_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "list":
            return _list_command(args)
        if args.command == "pick":
            return _select_and_copy(args)
        if args.command == "preshoot":
            return _preshoot_command(args)
        parser.error("unknown command")
    except (MetadataError, OSError, ValueError, RuntimeError) as exc:
        print(f"错误：{exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
