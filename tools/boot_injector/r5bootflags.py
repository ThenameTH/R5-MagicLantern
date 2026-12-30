"""R5 boot-marker inspection and planning (pure functions, no device access).

The rules follow the original EOS R5 2.2.1 / Magic Lantern boot markers:

* FAT32: EOS_DEVELOP at byte 71 (0x47) and BOOTDISK at byte 92 (0x5C)
  of the primary partition boot sector. The backup boot sector is not changed.
* exFAT: BOOTDISK at byte 122 and EOS_DEVELOP at byte 130 of both the main and
  backup boot regions, plus both exFAT checksum sectors. The checksum is the
  Microsoft exFAT spec 3.4 rotate-right/add checksum, excluding bytes 106,
  107 and 112 in each region.

Only 512-byte sectors and MBR cards with exactly one partition are accepted.
This module never opens a device and never writes anything.
"""
from __future__ import annotations

from dataclasses import dataclass
import hashlib
import struct

SECTOR = 512
AREA_SECTORS = 24
AREA_BYTES = AREA_SECTORS * SECTOR
MBR_BYTES = SECTOR

FAT32 = "FAT32"
EXFAT = "exFAT"

BOOTDISK = b"BOOTDISK"
EOS_DEVELOP = b"EOS_DEVELOP"

# (name, partition-relative byte offset, expected value)
FAT32_MARKERS = (("EOS_DEVELOP", 0x47, EOS_DEVELOP), ("BOOTDISK", 0x5C, BOOTDISK))
EXFAT_MARKERS = (("BOOTDISK", 122, BOOTDISK), ("EOS_DEVELOP", 130, EOS_DEVELOP))

MBR_TYPES = {FAT32: frozenset({0x0B, 0x0C}), EXFAT: frozenset({0x07})}

EXFAT_REGION_SECTORS = 12
EXFAT_REGION_BYTES = EXFAT_REGION_SECTORS * SECTOR
EXFAT_CHECKSUMMED_BYTES = 11 * SECTOR
EXFAT_CHECKSUM_OFFSET = 11 * SECTOR
# Bytes excluded from the exFAT checksum (VolumeFlags and PercentInUse). They
# can legitimately change when the volume is mounted.
EXFAT_DYNAMIC = frozenset({106, 107, 112})
EXFAT_BOOTCODE_FILL = 0xF4
EXFAT_REGIONS = (("backup", EXFAT_REGION_BYTES), ("main", 0))

FAT32_MIN_CLUSTERS = 65525
FAT32_MAX_CLUSTERS = 0x0FFFFFF5 - 2
EXFAT_MAX_CLUSTERS = 0xFFFFFFF5 - 2


class BootFlagError(Exception):
    """A safe refusal or validation failure with a user-readable message."""

    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


def _require(ok: bool, code: str, message: str) -> None:
    if not ok:
        raise BootFlagError(code, message)


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


# -- MBR ----------------------------------------------------------------------


@dataclass(frozen=True)
class MbrFacts:
    slot: int
    status: int
    ptype: int
    start_lba: int
    sectors: int

    @property
    def start_bytes(self) -> int:
        return self.start_lba * SECTOR

    @property
    def size_bytes(self) -> int:
        return self.sectors * SECTOR


def parse_mbr(mbr: bytes, *, disk_bytes: int) -> MbrFacts:
    """Require one primary MBR partition inside the disk and return its facts."""
    _require(len(mbr) == MBR_BYTES, "mbr_length", "MBR 必须是 512 字节。")
    _require(mbr[510:512] == b"\x55\xaa", "mbr_signature", "卡上没有 MBR 分区表（缺少 55AA 签名）。请在相机里格式化这张卡。")
    _require(
        mbr[3:11] != b"EXFAT   " and mbr[82:90] != b"FAT32   ",
        "no_partition_table",
        "卡上是无分区表的文件系统（superfloppy），不支持。请在相机里格式化这张卡。",
    )
    entries = [(i, mbr[446 + 16 * i: 462 + 16 * i]) for i in range(4)]
    used = [(i, e) for i, e in entries if e != bytes(16)]
    _require(len(used) == 1, "mbr_partition_count", f"这张卡上有 {len(used)} 个分区；本工具只支持相机格式化的单分区卡。")
    slot, entry = used[0]
    status, ptype = entry[0], entry[4]
    start, count = struct.unpack_from("<II", entry, 8)
    _require(ptype != 0xEE, "gpt", "这张卡使用 GPT 分区表；R5 相机格式化的卡使用 MBR。请在相机里重新格式化。")
    _require(status in (0x00, 0x80), "mbr_status", f"MBR 分区状态 0x{status:02x} 无效。")
    _require(start >= 1 and count >= 1, "mbr_range", "MBR 分区的起始扇区或大小无效。")
    _require(
        (start + count) * SECTOR <= disk_bytes,
        "mbr_beyond_disk",
        f"MBR 分区末尾（{(start + count) * SECTOR:,} 字节）超出卡容量（{disk_bytes:,} 字节）。",
    )
    return MbrFacts(slot, status, ptype, start, count)


# -- exFAT checksum -----------------------------------------------------------


def exfat_checksum_step(checksum: int, value: int) -> int:
    """Rotate the 32-bit checksum right by one, then add the byte, mod 2^32."""
    return ((((checksum & 1) << 31) | (checksum >> 1)) + value) & 0xFFFFFFFF


def exfat_boot_checksum(region: bytes) -> int:
    _require(len(region) >= EXFAT_CHECKSUMMED_BYTES, "exfat_length", "exFAT 引导区长度不足。")
    checksum = 0
    for index in range(EXFAT_CHECKSUMMED_BYTES):
        if index not in EXFAT_DYNAMIC:
            checksum = exfat_checksum_step(checksum, region[index])
    return checksum


def exfat_checksum_sector(checksum: int) -> bytes:
    return struct.pack("<I", checksum) * (SECTOR // 4)


# -- volume facts -------------------------------------------------------------


@dataclass(frozen=True)
class Marker:
    name: str
    offset: int
    value: bytes
    present: bool

    @property
    def observed(self) -> bytes:
        return self.value


@dataclass(frozen=True)
class VolumeFacts:
    filesystem: str
    mbr: MbrFacts
    serial: int
    volume_sectors: int
    cluster_bytes: int
    markers: tuple[Marker, ...]
    details: dict

    @property
    def markers_present(self) -> bool:
        return bool(self.markers) and all(m.present for m in self.markers)

    @property
    def any_marker_present(self) -> bool:
        return any(m.present for m in self.markers)

    @property
    def serial_hex(self) -> str:
        return f"{self.serial:08X}"

    @property
    def state_text(self) -> str:
        if self.markers_present:
            return "已注入"
        if self.any_marker_present:
            return "部分注入"
        return "未注入"


def _u16(b: bytes, o: int) -> int:
    return struct.unpack_from("<H", b, o)[0]


def _u32(b: bytes, o: int) -> int:
    return struct.unpack_from("<I", b, o)[0]


def detect_filesystem(sector0: bytes) -> str:
    if sector0[3:11] == b"EXFAT   ":
        return EXFAT
    if sector0[82:90] == b"FAT32   ":
        return FAT32
    if sector0[54:62] in (b"FAT16   ", b"FAT12   ", b"FAT     "):
        raise BootFlagError("fat16", "这张卡是 FAT16/FAT12；R5 2.2.1 的引导卡应为 FAT32 或 exFAT。请在相机里格式化。")
    if sector0[3:11] == b"NTFS    ":
        raise BootFlagError("ntfs", "这张卡是 NTFS；请在相机里格式化。")
    raise BootFlagError("unknown_filesystem", "分区不是 FAT32 或 exFAT；请在相机里格式化这张卡。")


def _fat32_facts(area: bytes, mbr: MbrFacts) -> VolumeFacts:
    s = area[:SECTOR]
    _require(s[510:512] == b"\x55\xaa", "fat32_signature", "FAT32 引导扇区缺少 55AA 签名。")
    _require((s[0] == 0xEB and s[2] == 0x90) or s[0] == 0xE9, "fat32_jump", "FAT32 引导扇区没有跳转指令。")
    bps, spc, reserved, fats = _u16(s, 11), s[13], _u16(s, 14), s[16]
    _require(bps == SECTOR, "sector_size", f"文件系统扇区大小是 {bps} 字节；本工具只支持 512 字节扇区。")
    _require(spc in (1, 2, 4, 8, 16, 32, 64, 128), "fat32_geometry", f"FAT32 每簇扇区数无效（{spc}）。")
    _require(reserved >= 1 and fats in (1, 2), "fat32_geometry", "FAT32 的保留扇区或 FAT 数量无效。")
    _require(_u16(s, 17) == 0 and _u16(s, 19) == 0 and _u16(s, 22) == 0, "fat32_geometry", "引导扇区包含 FAT12/16 字段，不是有效的 FAT32。")
    total, fat_size, hidden = _u32(s, 32), _u32(s, 36), _u32(s, 28)
    _require(_u16(s, 42) == 0, "fat32_version", "不支持的 FAT32 版本。")
    _require(s[66] == 0x29, "fat32_bootsig", "FAT32 引导扇区没有扩展引导签名 0x29，无法定位卷标字段。")
    first_data = reserved + fats * fat_size
    _require(fat_size > 0 and total > first_data, "fat32_geometry", "FAT32 卷没有有效数据区。")
    clusters = (total - first_data) // spc
    _require(FAT32_MIN_CLUSTERS <= clusters <= FAT32_MAX_CLUSTERS, "fat32_geometry", f"FAT32 簇数量异常（{clusters}）。")
    _require(fat_size * SECTOR // 4 >= clusters + 2, "fat32_geometry", "FAT 表的空间不足以覆盖数据区。")
    _require(2 <= _u32(s, 44) < clusters + 2, "fat32_geometry", "FAT32 根目录簇超出卷范围。")
    fsinfo, backup = _u16(s, 48), _u16(s, 50)
    _require(1 <= fsinfo < reserved, "fat32_geometry", "FSInfo 扇区不在保留区范围内。")
    _require(1 <= backup < min(reserved, AREA_SECTORS) and backup != fsinfo, "fat32_backup", f"FAT32 备份引导扇区位置无效（{backup}）。")
    copy = area[backup * SECTOR:(backup + 1) * SECTOR]
    _require(copy[11:64] == s[11:64] and copy[510:512] == b"\x55\xaa", "fat32_backup", f"FAT32 备份引导扇区（扇区 {backup}）与主引导扇区不一致。")
    _require(hidden == mbr.start_lba, "geometry_mismatch", f"引导扇区的分区起点（{hidden}）和 MBR（{mbr.start_lba}）不一致。")
    _require(total <= mbr.sectors, "geometry_mismatch", f"卷大小（{total} 扇区）超过分区大小（{mbr.sectors} 扇区）。")
    markers = []
    for name, offset, value in FAT32_MARKERS:
        observed = s[offset:offset + len(value)]
        markers.append(Marker(name, offset, observed, observed == value))
    return VolumeFacts(
        FAT32, mbr, _u32(s, 67), total, bps * spc, tuple(markers),
        {
            "reserved_sectors": reserved,
            "fats": fats,
            "fat_sectors": fat_size,
            "clusters": clusters,
            "fsinfo_sector": fsinfo,
            "backup_boot_sector": backup,
            "label_field": s[71:82].decode("ascii", "replace"),
            "boot_code_field": s[92:100].hex(),
            "canon_basic_script_marker": s[496:502] == b"SCRIPT",
        },
    )


def _exfat_region(region: bytes, name: str, base: int, mbr: MbrFacts) -> dict:
    where = f"exFAT 的 {name} 引导区"
    _require(region[0:3] == b"\xeb\x76\x90", "exfat_jump", f"{where}的 JumpBoot 不是 EB 76 90。")
    _require(region[3:11] == b"EXFAT   ", "exfat_name", f"{where}的 FileSystemName 不是 EXFAT。")
    _require(region[11:64] == bytes(53), "exfat_mustbezero", f"{where}的 MustBeZero 区域不是全零。")
    _require(region[510:512] == b"\x55\xaa", "exfat_signature", f"{where}缺少 55AA 签名。")
    shift, spc_shift, fats = region[108], region[109], region[110]
    _require(shift == 9, "sector_size", f"{where}的扇区大小不是 512 字节；本工具只支持 512 字节扇区。")
    _require(spc_shift <= 25 - shift, "exfat_geometry", f"{where}的 SectorsPerClusterShift 无效。")
    _require(fats in (1, 2), "exfat_geometry", f"{where}的 NumberOfFats 不是 1 或 2。")
    revision = _u16(region, 104)
    _require(revision >> 8 == 1, "exfat_revision", f"{where}的修订版本不受支持（0x{revision:04x}）。")
    part_offset, volume_length = struct.unpack_from("<QQ", region, 64)
    fat_offset, fat_length, heap, clusters, root, serial = struct.unpack_from("<IIIIII", region, 80)
    spc = 1 << spc_shift
    _require(volume_length >= 2048, "exfat_geometry", f"{where}的 VolumeLength 小于 1 MiB。")
    _require(fat_offset >= AREA_SECTORS and fat_length >= 1, "exfat_geometry", f"{where}的 FAT 与引导区重叠。")
    _require(fat_offset + fat_length * fats <= heap < volume_length, "exfat_geometry", f"{where}的 FAT/簇区重叠或超出卷范围。")
    _require(1 <= clusters <= EXFAT_MAX_CLUSTERS and heap + clusters * spc <= volume_length, "exfat_geometry", f"{where}的 ClusterCount 超出卷范围。")
    _require(fat_length * SECTOR // 4 >= clusters + 2, "exfat_geometry", f"{where}的 FAT 太小。")
    _require(2 <= root <= clusters + 1, "exfat_geometry", f"{where}的根目录簇超出范围。")
    _require(part_offset == mbr.start_lba, "geometry_mismatch", f"{where}的 PartitionOffset（{part_offset}）和 MBR（{mbr.start_lba}）不一致。")
    _require(volume_length <= mbr.sectors, "geometry_mismatch", f"{where}的卷大小（{volume_length} 扇区）超过分区大小（{mbr.sectors} 扇区）。")
    for sector in range(1, 9):
        _require(region[sector * SECTOR + 508:(sector + 1) * SECTOR] == b"\x00\x00\x55\xaa", "exfat_extended", f"{where}的扩展引导扇区 {sector} 缺少 000055AA 签名。")
    computed = exfat_boot_checksum(region)
    stored = region[EXFAT_CHECKSUM_OFFSET:EXFAT_REGION_BYTES]
    _require(stored == exfat_checksum_sector(computed), "exfat_checksum", f"{where}的引导校验和损坏（计算值 {computed:08X}）。请先在相机里检查这张卡。")
    markers = []
    for marker, offset, value in EXFAT_MARKERS:
        observed = region[offset:offset + len(value)]
        markers.append(Marker(marker, base + offset, observed, observed == value))
    return {
        "geometry": (part_offset, volume_length, fat_offset, fat_length, heap, clusters, root, serial, revision, shift, spc_shift, fats, region[111]),
        "serial": serial,
        "volume_length": volume_length,
        "cluster_bytes": SECTOR * spc,
        "volume_flags": _u16(region, 106),
        "percent_in_use": region[112],
        "checksum": computed,
        "markers": markers,
    }


def _exfat_facts(area: bytes, mbr: MbrFacts) -> VolumeFacts:
    regions = {name: _exfat_region(area[base:base + EXFAT_REGION_BYTES], name, base, mbr)
               for name, base in (("main", 0), ("backup", EXFAT_REGION_BYTES))}
    _require(regions["main"]["geometry"] == regions["backup"]["geometry"], "exfat_backup", "exFAT 主、备引导区描述的不是同一个卷。")
    main = regions["main"]
    return VolumeFacts(
        EXFAT, mbr, main["serial"], main["volume_length"], main["cluster_bytes"],
        tuple(regions["main"]["markers"] + regions["backup"]["markers"]),
        {
            "checksums": {name: f"{r['checksum']:08X}" for name, r in regions.items()},
            "volume_flags": {name: r["volume_flags"] for name, r in regions.items()},
            "percent_in_use": {name: r["percent_in_use"] for name, r in regions.items()},
        },
    )


def inspect(mbr: bytes, area: bytes, *, disk_bytes: int) -> VolumeFacts:
    """Validate MBR + 24-sector boot area and return filesystem facts."""
    _require(len(area) == AREA_BYTES, "area_length", f"引导区必须是 {AREA_BYTES} 字节，实际 {len(area)} 字节。")
    facts = parse_mbr(mbr, disk_bytes=disk_bytes)
    filesystem = detect_filesystem(area[:SECTOR])
    _require(facts.ptype in MBR_TYPES[filesystem], "geometry_mismatch", f"MBR 分区类型 0x{facts.ptype:02x} 与 {filesystem} 不匹配。")
    return _fat32_facts(area, facts) if filesystem == FAT32 else _exfat_facts(area, facts)


def check_os_geometry(facts: VolumeFacts, *, partition_offset: int, partition_size: int) -> None:
    """Require the OS-reported partition offset/size to agree with the MBR."""
    _require(
        partition_offset == facts.mbr.start_bytes and partition_size == facts.mbr.size_bytes,
        "geometry_mismatch",
        "Windows 报告的分区位置/大小与 MBR 不一致；为避免写错分区，已拒绝操作。",
    )


# -- plans --------------------------------------------------------------------


@dataclass(frozen=True)
class SectorWrite:
    offset: int
    before: bytes
    after: bytes

    @property
    def sector(self) -> int:
        return self.offset // SECTOR


@dataclass(frozen=True)
class Plan:
    kind: str  # "inject" or "clear"
    facts: VolumeFacts
    before_area: bytes
    after_area: bytes
    writes: tuple[SectorWrite, ...]
    notes: tuple[str, ...] = ()
    after_markers_present: bool = True

    @property
    def writes_needed(self) -> bool:
        return bool(self.writes)

    @property
    def sectors(self) -> list[int]:
        return [w.sector for w in self.writes]

    def to_dict(self) -> dict:
        return {
            "kind": self.kind,
            "filesystem": self.facts.filesystem,
            "volume_serial": self.facts.serial_hex,
            "partition_start_lba": self.facts.mbr.start_lba,
            "partition_sectors": self.facts.mbr.sectors,
            "volume_sectors": self.facts.volume_sectors,
            "before_area_sha256": sha256(self.before_area),
            "after_area_sha256": sha256(self.after_area),
            "writes_needed": self.writes_needed,
            "sectors_in_write_order": self.sectors,
            "notes": list(self.notes),
        }


def _label(filesystem: str):
    def label(offset: int) -> str:
        if filesystem == FAT32:
            for name, start, value in FAT32_MARKERS:
                if start <= offset < start + len(value):
                    return f"{name} marker, FAT32 boot sector byte {start}"
            return f"FAT32 boot sector byte {offset}"
        region = "backup" if offset >= EXFAT_REGION_BYTES else "main"
        local = offset % EXFAT_REGION_BYTES
        if local >= EXFAT_CHECKSUM_OFFSET:
            return f"{region} exFAT checksum sector (partition sector {offset // SECTOR})"
        if 122 <= local < 141:
            return f"{region} exFAT boot region BOOTDISK/EOS_DEVELOP (bytes 122..140)"
        return f"{region} exFAT boot region byte {local}"
    return label


def _mark(area: bytes, filesystem: str, *, inject: bool) -> bytes:
    after = bytearray(area)
    if filesystem == FAT32:
        if inject:
            for _, offset, value in FAT32_MARKERS:
                after[offset:offset + len(value)] = value
        else:
            # A standard FAT32 volume label and zeroed boot-code field.
            after[0x47:0x47 + len(EOS_DEVELOP)] = b"NO NAME    "[:len(EOS_DEVELOP)]
            after[0x5C:0x5C + len(BOOTDISK)] = bytes(len(BOOTDISK))
    else:
        for _, base in EXFAT_REGIONS:
            for _, offset, value in EXFAT_MARKERS:
                after[base + offset:base + offset + len(value)] = value if inject else bytes([EXFAT_BOOTCODE_FILL]) * len(value)
            region = bytes(after[base:base + EXFAT_REGION_BYTES])
            after[base + EXFAT_CHECKSUM_OFFSET:base + EXFAT_REGION_BYTES] = exfat_checksum_sector(exfat_boot_checksum(region))
    return bytes(after)


def _sector_writes(before: bytes, after: bytes, filesystem: str) -> tuple[SectorWrite, ...]:
    if filesystem == FAT32:
        order = [0]
    else:
        # A region stays valid at every step: backup marker sector, backup
        # checksum, main marker sector, main checksum.
        order = [12, 23, 0, 11]
    writes = []
    for sector in order:
        start = sector * SECTOR
        b, a = before[start:start + SECTOR], after[start:start + SECTOR]
        if b != a:
            writes.append(SectorWrite(start, b, a))
    return tuple(writes)


def plan_inject(mbr: bytes, area: bytes, *, disk_bytes: int) -> Plan:
    facts = inspect(mbr, area, disk_bytes=disk_bytes)
    if facts.markers_present:
        return Plan("inject", facts, area, area, (), ("卡上已经同时有 EOS_DEVELOP 和 BOOTDISK，无需写入。",), True)
    after = _mark(area, facts.filesystem, inject=True)
    check = inspect(mbr, after, disk_bytes=disk_bytes)
    _require(check.markers_present, "plan_self_check", "内部检查失败：注入后的引导区验证不通过。")
    _require(check.serial == facts.serial and check.volume_sectors == facts.volume_sectors, "plan_self_check", "内部检查失败：文件系统身份发生了变化。")
    writes = _sector_writes(area, after, facts.filesystem)
    notes = []
    if facts.filesystem == FAT32:
        notes.append(f"FAT32 备份引导扇区（扇区 {facts.details['backup_boot_sector']}）保持不变。")
    return Plan("inject", facts, area, after, writes, tuple(notes), True)


def plan_clear(mbr: bytes, area: bytes, *, disk_bytes: int) -> Plan:
    facts = inspect(mbr, area, disk_bytes=disk_bytes)
    if not facts.any_marker_present:
        return Plan("clear", facts, area, area, (), ("卡上没有 EOS_DEVELOP/BOOTDISK 标记，无需清除。",), False)
    after = _mark(area, facts.filesystem, inject=False)
    check = inspect(mbr, after, disk_bytes=disk_bytes)
    _require(not check.any_marker_present, "plan_self_check", "内部检查失败：清除后的引导区仍有标记。")
    _require(check.serial == facts.serial and check.volume_sectors == facts.volume_sectors, "plan_self_check", "内部检查失败：文件系统身份发生了变化。")
    writes = _sector_writes(area, after, facts.filesystem)
    return Plan("clear", facts, area, after, writes, (), False)


def verify_readback(plan: Plan, mbr: bytes, area: bytes, *, disk_bytes: int) -> list[str]:
    """Return human-readable problems after writing; an empty list means PASS."""
    problems: list[str] = []
    if len(area) != AREA_BYTES:
        return [f"回读的引导区长度错误（{len(area)} 字节）。"]
    for w in plan.writes:
        if area[w.offset:w.offset + SECTOR] != w.after:
            problems.append(f"扇区 {w.sector} 的回读内容与写入内容不一致。")
    try:
        facts = inspect(mbr, area, disk_bytes=disk_bytes)
        if facts.markers_present != plan.after_markers_present:
            problems.append("回读的引导标记状态与计划不一致。")
        if facts.serial != plan.facts.serial or facts.volume_sectors != plan.facts.volume_sectors:
            problems.append("回读的文件系统身份与写入前不一致。")
    except BootFlagError as exc:
        problems.append(f"回读的引导区无法通过校验：{exc.message}")
    return problems
