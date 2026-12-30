#!/usr/bin/env python3
"""Offline tests for the R5 boot-marker logic and Win32 raw handle wrapper.

Run from this directory:
    python test_bootflags.py
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import r5bootflags as bf
import winraw as wr

ROOT = HERE.parents[1]
BACKUPS = Path(os.environ.get("R5_BOOT_TEST_BACKUPS", ROOT / "backups"))
EXFAT_FIX = BACKUPS / "new-128gb-before-prepare-20261227"
FAT32_BOOT = BACKUPS / "32gb-card-original-bootarea.bin"

SECTOR = 512
AREA = 24 * SECTOR


def make_exfat_mbr(disk_bytes: int = 128177930240, start_lba: int = 32768, sectors: int = 250314752) -> bytes:
    mbr = bytearray(512)
    struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\0\0\0", 0x07, b"\0\0\0", start_lba, sectors)
    mbr[510:512] = b"\x55\xaa"
    return bytes(mbr)


def make_fat32_mbr(start_lba: int, sectors: int, ptype: int = 0x0C) -> bytes:
    mbr = bytearray(512)
    struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\0\0\0", ptype, b"\0\0\0", start_lba, sectors)
    mbr[510:512] = b"\x55\xaa"
    return bytes(mbr)


class BootFlagTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        if not all(p.exists() for p in (EXFAT_FIX / "bootarea.before.bin",
                                        EXFAT_FIX / "bootarea.after.bin",
                                        EXFAT_FIX / "mbr.geometry-from-windows.bin",
                                        EXFAT_FIX / "plan.json",
                                        FAT32_BOOT)):
            raise unittest.SkipTest(
                "Local R5 boot-area test fixtures are not included in this repository. "
                "Set R5_BOOT_TEST_BACKUPS to a folder containing them to run these checks."
            )
        cls.exfat_before = (EXFAT_FIX / "bootarea.before.bin").read_bytes()
        cls.exfat_after = (EXFAT_FIX / "bootarea.after.bin").read_bytes()
        cls.exfat_mbr = (EXFAT_FIX / "mbr.geometry-from-windows.bin").read_bytes()
        plan = json.loads((EXFAT_FIX / "plan.json").read_text(encoding="utf-8"))
        cls.exfat_disk_bytes = 128177930240
        cls.exfat_before_sha = plan["before_area_sha256"]
        cls.exfat_after_sha = plan["after_area_sha256"]
        cls.fat32_area = FAT32_BOOT.read_bytes()
        s = cls.fat32_area[:512]
        cls.fat32_start = struct.unpack_from("<I", s, 28)[0]
        cls.fat32_total = struct.unpack_from("<I", s, 32)[0]
        cls.fat32_mbr = make_fat32_mbr(cls.fat32_start, cls.fat32_total)
        cls.fat32_disk_bytes = (cls.fat32_start + cls.fat32_total) * 512

    def test_exfat_inspect_before(self) -> None:
        facts = bf.inspect(self.exfat_mbr, self.exfat_before, disk_bytes=self.exfat_disk_bytes)
        self.assertEqual(facts.filesystem, bf.EXFAT)
        self.assertFalse(facts.markers_present)
        self.assertFalse(facts.any_marker_present)
        self.assertEqual(facts.state_text, "未注入")
        self.assertEqual(bf.sha256(self.exfat_before), self.exfat_before_sha)

    def test_exfat_inject_matches_reference_after(self) -> None:
        plan = bf.plan_inject(self.exfat_mbr, self.exfat_before, disk_bytes=self.exfat_disk_bytes)
        self.assertTrue(plan.writes_needed)
        self.assertEqual(plan.sectors, [12, 23, 0, 11])
        self.assertEqual(plan.after_area, self.exfat_after)
        self.assertEqual(bf.sha256(plan.after_area), self.exfat_after_sha)
        facts = bf.inspect(self.exfat_mbr, plan.after_area, disk_bytes=self.exfat_disk_bytes)
        self.assertTrue(facts.markers_present)
        self.assertEqual(facts.state_text, "已注入")
        self.assertEqual(bf.verify_readback(plan, self.exfat_mbr, self.exfat_after, disk_bytes=self.exfat_disk_bytes), [])

    def test_exfat_inject_idempotent(self) -> None:
        plan = bf.plan_inject(self.exfat_mbr, self.exfat_after, disk_bytes=self.exfat_disk_bytes)
        self.assertFalse(plan.writes_needed)
        self.assertEqual(plan.after_area, self.exfat_after)

    def test_exfat_clear_round_trip(self) -> None:
        plan = bf.plan_clear(self.exfat_mbr, self.exfat_after, disk_bytes=self.exfat_disk_bytes)
        self.assertTrue(plan.writes_needed)
        self.assertEqual(plan.after_area, self.exfat_before)
        self.assertEqual(plan.sectors, [12, 23, 0, 11])
        facts = bf.inspect(self.exfat_mbr, plan.after_area, disk_bytes=self.exfat_disk_bytes)
        self.assertFalse(facts.markers_present)
        self.assertEqual(facts.state_text, "未注入")

    def test_verify_readback_detects_corruption(self) -> None:
        plan = bf.plan_inject(self.exfat_mbr, self.exfat_before, disk_bytes=self.exfat_disk_bytes)
        bad = bytearray(self.exfat_after)
        bad[123] ^= 0x01  # inside BOOTDISK in main boot region
        problems = bf.verify_readback(plan, self.exfat_mbr, bytes(bad), disk_bytes=self.exfat_disk_bytes)
        self.assertTrue(problems)

    def test_mbr_rejects_gpt_and_multi_partition(self) -> None:
        gpt = bytearray(make_exfat_mbr())
        gpt[446 + 4] = 0xEE
        with self.assertRaises(bf.BootFlagError) as cm:
            bf.parse_mbr(bytes(gpt), disk_bytes=self.exfat_disk_bytes)
        self.assertEqual(cm.exception.code, "gpt")
        multi = bytearray(make_exfat_mbr())
        entry = bytes(multi[446:462])
        multi[462:478] = entry
        with self.assertRaises(bf.BootFlagError) as cm:
            bf.parse_mbr(bytes(multi), disk_bytes=self.exfat_disk_bytes)
        self.assertEqual(cm.exception.code, "mbr_partition_count")

    def test_os_geometry_check(self) -> None:
        facts = bf.inspect(self.exfat_mbr, self.exfat_before, disk_bytes=self.exfat_disk_bytes)
        bf.check_os_geometry(facts, partition_offset=32768 * 512, partition_size=250314752 * 512)
        with self.assertRaises(bf.BootFlagError):
            bf.check_os_geometry(facts, partition_offset=32768 * 512, partition_size=250314752 * 512 - 512)

    def test_fat32_inspect_and_inject(self) -> None:
        facts = bf.inspect(self.fat32_mbr, self.fat32_area, disk_bytes=self.fat32_disk_bytes)
        self.assertEqual(facts.filesystem, bf.FAT32)
        self.assertFalse(facts.markers_present)
        self.assertEqual(self.fat32_area[71:82], b"NO NAME    ")
        plan = bf.plan_inject(self.fat32_mbr, self.fat32_area, disk_bytes=self.fat32_disk_bytes)
        self.assertTrue(plan.writes_needed)
        self.assertEqual(plan.sectors, [0])
        after = plan.after_area
        self.assertEqual(after[71:82], bf.EOS_DEVELOP)
        self.assertEqual(after[92:100], bf.BOOTDISK)
        check = bf.inspect(self.fat32_mbr, after, disk_bytes=self.fat32_disk_bytes)
        self.assertTrue(check.markers_present)
        self.assertEqual(bf.verify_readback(plan, self.fat32_mbr, after, disk_bytes=self.fat32_disk_bytes), [])
        cleared = bf.plan_clear(self.fat32_mbr, after, disk_bytes=self.fat32_disk_bytes)
        self.assertTrue(cleared.writes_needed)
        cleared_facts = bf.inspect(self.fat32_mbr, cleared.after_area, disk_bytes=self.fat32_disk_bytes)
        self.assertFalse(cleared_facts.markers_present)


class RawHandleTests(unittest.TestCase):
    def test_raw_handle_reads_writes_and_flushes_file(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "raw-test.bin"
            original = bytes(range(256)) * 48  # 12288 bytes
            p.write_bytes(original)
            with wr.RawHandle.open(str(p), write=True) as h:
                h.seek(0)
                self.assertEqual(h.read(AREA), original)
                h.seek(SECTOR)
                h.write(b"\xA5" * SECTOR)
                h.flush()
                h.seek(SECTOR)
                self.assertEqual(h.read(SECTOR), b"\xA5" * SECTOR)
            self.assertEqual(p.read_bytes()[SECTOR:2 * SECTOR], b"\xA5" * SECTOR)


if __name__ == "__main__":
    unittest.main(verbosity=2)
