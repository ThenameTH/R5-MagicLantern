"""Windows GUI backend for the R5 boot-marker injector.

Raw disk writes are performed only through a locked and dismounted volume
handle. The whole physical drive is opened read-only for MBR/boot-area
validation. No partition table or filesystem data sector is modified.
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
from dataclasses import dataclass
import base64
import datetime as _dt
import json
import os
from pathlib import Path
import subprocess
import sys
import time

import r5bootflags as bf

APP_NAME = "R5 ML Boot Injector"
APP_VERSION = "1.0.0"

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
FILE_SHARE_READ = 0x00000001
FILE_SHARE_WRITE = 0x00000002
OPEN_EXISTING = 3
FILE_ATTRIBUTE_NORMAL = 0x80
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

FSCTL_LOCK_VOLUME = 0x00090018
FSCTL_UNLOCK_VOLUME = 0x0009001C
FSCTL_DISMOUNT_VOLUME = 0x00090020

CREATE_NO_WINDOW = 0x08000000


class DiskError(Exception):
    """User-facing disk or operating-system error."""


class NotAdminError(DiskError):
    pass


# -- Win32 raw handles --------------------------------------------------------


_kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
_kernel32.CreateFileW.argtypes = [
    wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
    wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE,
]
_kernel32.CreateFileW.restype = wintypes.HANDLE
_kernel32.SetFilePointerEx.argtypes = [wintypes.HANDLE, ctypes.c_longlong, ctypes.POINTER(ctypes.c_longlong), wintypes.DWORD]
_kernel32.SetFilePointerEx.restype = wintypes.BOOL
_kernel32.ReadFile.argtypes = [wintypes.HANDLE, wintypes.LPVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID]
_kernel32.ReadFile.restype = wintypes.BOOL
_kernel32.WriteFile.argtypes = [wintypes.HANDLE, wintypes.LPCVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID]
_kernel32.WriteFile.restype = wintypes.BOOL
_kernel32.DeviceIoControl.argtypes = [
    wintypes.HANDLE, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD,
    wintypes.LPVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID,
]
_kernel32.DeviceIoControl.restype = wintypes.BOOL
_kernel32.FlushFileBuffers.argtypes = [wintypes.HANDLE]
_kernel32.FlushFileBuffers.restype = wintypes.BOOL
_kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
_kernel32.CloseHandle.restype = wintypes.BOOL


class RawHandle:
    """Read/write a Windows raw volume or a raw physical drive."""

    def __init__(self, path: str, handle: int):
        self.path = path
        self.handle = handle
        self.closed = False

    @classmethod
    def open(cls, path: str, *, write: bool) -> "RawHandle":
        access = GENERIC_READ | (GENERIC_WRITE if write else 0)
        handle = _kernel32.CreateFileW(
            path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, None,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, None,
        )
        if not handle or handle == INVALID_HANDLE_VALUE:
            err = ctypes.get_last_error()
            raise DiskError(f"无法打开 {path}：{ctypes.FormatError(err).strip()}（错误 {err}）。")
        return cls(path, handle)

    def close(self) -> None:
        if not self.closed:
            _kernel32.CloseHandle(self.handle)
            self.closed = True

    def __enter__(self) -> "RawHandle":
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        self.close()

    def seek(self, offset: int) -> None:
        new_pos = ctypes.c_longlong()
        if not _kernel32.SetFilePointerEx(self.handle, ctypes.c_longlong(offset), ctypes.byref(new_pos), 0):
            err = ctypes.get_last_error()
            raise DiskError(f"定位 {self.path} 到 {offset} 失败：{ctypes.FormatError(err).strip()}（错误 {err}）。")

    def read(self, length: int) -> bytes:
        buf = ctypes.create_string_buffer(length)
        done = 0
        while done < length:
            n = wintypes.DWORD()
            if not _kernel32.ReadFile(self.handle, ctypes.byref(buf, done), length - done, ctypes.byref(n), None):
                err = ctypes.get_last_error()
                raise DiskError(f"读取 {self.path} 失败：{ctypes.FormatError(err).strip()}（错误 {err}）。")
            if n.value == 0:
                raise DiskError(f"读取 {self.path} 时提前到达末尾（已读 {done}/{length} 字节）。")
            done += n.value
        return buf.raw[:length]

    def write(self, data: bytes) -> None:
        if len(data) % bf.SECTOR:
            raise DiskError("内部错误：原始写入长度不是整扇区。")
        buf = ctypes.create_string_buffer(data, len(data))
        done = 0
        while done < len(data):
            n = wintypes.DWORD()
            if not _kernel32.WriteFile(self.handle, ctypes.byref(buf, done), len(data) - done, ctypes.byref(n), None):
                err = ctypes.get_last_error()
                raise DiskError(f"写入 {self.path} 失败：{ctypes.FormatError(err).strip()}（错误 {err}）。")
            if n.value == 0:
                raise DiskError(f"写入 {self.path} 时返回 0 字节。")
            done += n.value

    def ioctl(self, code: int) -> bool:
        returned = wintypes.DWORD()
        ok = _kernel32.DeviceIoControl(self.handle, code, None, 0, None, 0, ctypes.byref(returned), None)
        return bool(ok)

    def flush(self) -> None:
        if not _kernel32.FlushFileBuffers(self.handle):
            err = ctypes.get_last_error()
            raise DiskError(f"刷新 {self.path} 写入缓存失败：{ctypes.FormatError(err).strip()}（错误 {err}）。")

    def lock(self, retries: int = 10, delay: float = 0.5) -> None:
        last_error = 0
        for attempt in range(retries):
            if self.ioctl(FSCTL_LOCK_VOLUME):
                return
            last_error = ctypes.get_last_error()
            if attempt + 1 < retries:
                time.sleep(delay)
        raise DiskError(
            "无法锁定卷：请关闭资源管理器、图片查看器、杀毒扫描等可能占用这张卡的窗口后重试，"
            f"或拔出重插卡。Windows 错误 {last_error}。"
        )

    def dismount(self) -> None:
        if not self.ioctl(FSCTL_DISMOUNT_VOLUME):
            err = ctypes.get_last_error()
            raise DiskError(f"无法卸载卷：{ctypes.FormatError(err).strip()}（错误 {err}）。")

    def unlock(self) -> None:
        self.ioctl(FSCTL_UNLOCK_VOLUME)


# -- Admin / shell helpers ----------------------------------------------------


def is_admin() -> bool:
    try:
        return bool(ctypes.windll.shell32.IsUserAnAdmin())
    except Exception:
        return False


def relaunch_as_admin() -> None:
    """Relaunch the current script/exe elevated via the UAC prompt."""
    if getattr(sys, "frozen", False):
        exe = sys.executable
        args = sys.argv[1:]
    else:
        exe = sys.executable
        args = [os.path.abspath(__file__)] + sys.argv[1:]
    params = subprocess.list2cmdline(args)
    result = ctypes.windll.shell32.ShellExecuteW(None, "runas", exe, params, None, 1)
    if result <= 32:
        raise DiskError("请求管理员权限失败（UAC 被取消或系统拒绝）。")


def open_folder(path: Path) -> None:
    path.mkdir(parents=True, exist_ok=True)
    os.startfile(str(path))  # type: ignore[attr-defined]


# -- Card enumeration ---------------------------------------------------------


@dataclass(frozen=True)
class VolumeInfo:
    letter: str
    filesystem: str
    label: str
    size: int
    free: int
    partition_offset: int
    partition_size: int

    @property
    def root(self) -> str:
        return f"{self.letter}:\\"


@dataclass(frozen=True)
class CardInfo:
    disk_index: int
    model: str
    serial: str
    size: int
    interface: str
    media_type: str
    bytes_per_sector: int
    volumes: tuple[VolumeInfo, ...]

    @property
    def device(self) -> str:
        return f"PhysicalDrive{self.disk_index}"

    @property
    def one_volume(self) -> VolumeInfo | None:
        return self.volumes[0] if len(self.volumes) == 1 else None


_ENUM_SCRIPT = r'''
$ErrorActionPreference='SilentlyContinue'
[Console]::OutputEncoding=[System.Text.Encoding]::UTF8
$out = @()
foreach ($d in Get-CimInstance Win32_DiskDrive | Where-Object { $_.MediaType -eq 'Removable Media' -or $_.InterfaceType -in @('SD','MMC') }) {
  $vols = @()
  foreach ($p in Get-Partition -DiskNumber $d.Index -ErrorAction SilentlyContinue) {
    $v = $p | Get-Volume -ErrorAction SilentlyContinue
    if ($v -and $v.DriveLetter -and [string]$v.DriveLetter -ne '') {
      $vols += [pscustomobject]@{
        Letter=[string]$v.DriveLetter; FileSystem=[string]$v.FileSystem; Label=[string]$v.FileSystemLabel;
        Size=[int64]$v.Size; Free=[int64]$v.SizeRemaining;
        PartitionOffset=[int64]$p.Offset; PartitionSize=[int64]$p.Size
      }
    }
  }
  $out += [pscustomobject]@{
    Index=[int]$d.Index; Model=[string]$d.Model; Serial=[string]$d.SerialNumber;
    Size=[int64]$d.Size; Interface=[string]$d.InterfaceType; MediaType=[string]$d.MediaType;
    BytesPerSector=[int]$d.BytesPerSector; Volumes=@($vols)
  }
}
$json = if ($out.Count -eq 0) { '[]' } else { $out | ConvertTo-Json -Depth 6 -Compress }
[Convert]::ToBase64String([System.Text.Encoding]::UTF8.GetBytes($json))
'''


def _as_list(value) -> list:
    if value is None:
        return []
    return value if isinstance(value, list) else [value]


def list_removable_cards() -> list[CardInfo]:
    """Return removable MBR cards with their volumes; empty list if none."""
    try:
        proc = subprocess.run(
            ["powershell.exe", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-Command", _ENUM_SCRIPT],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            creationflags=CREATE_NO_WINDOW, timeout=30,
        )
    except Exception as exc:
        raise DiskError(f"无法查询可移动磁盘：{exc}") from exc
    if proc.returncode != 0:
        msg = proc.stderr.decode("utf-8", "replace").strip()
        raise DiskError(f"PowerShell 查询磁盘失败：{msg or '未知错误'}")
    raw = proc.stdout.strip()
    if not raw:
        return []
    try:
        text = base64.b64decode(raw, validate=True).decode("utf-8")
        data = json.loads(text)
    except Exception as exc:
        raise DiskError(f"磁盘查询结果无法解析：{raw[:200]!r}") from exc
    cards: list[CardInfo] = []
    system_drive = os.environ.get("SystemDrive", "").rstrip(":\\").upper()
    for d in _as_list(data):
        if not isinstance(d, dict):
            continue
        vols = []
        for v in _as_list(d.get("Volumes")):
            if not isinstance(v, dict):
                continue
            letter = str(v.get("Letter") or "").strip().upper()
            if let := letter:
                if len(let) > 1:
                    let = let[0]
                if let == system_drive:
                    continue
            size = int(v.get("Size") or 0)
            free = int(v.get("Free") or 0)
            vols.append(VolumeInfo(
                letter=let,
                filesystem=str(v.get("FileSystem") or ""),
                label=str(v.get("Label") or ""),
                size=size,
                free=free,
                partition_offset=int(v.get("PartitionOffset") or 0),
                partition_size=int(v.get("PartitionSize") or 0),
            ))
        cards.append(CardInfo(
            disk_index=int(d.get("Index") or 0),
            model=str(d.get("Model") or "").strip(),
            serial=str(d.get("Serial") or "").strip(),
            size=int(d.get("Size") or 0),
            interface=str(d.get("Interface") or ""),
            media_type=str(d.get("MediaType") or ""),
            bytes_per_sector=int(d.get("BytesPerSector") or 0),
            volumes=tuple(vols),
        ))
    cards.sort(key=lambda c: c.disk_index)
    return cards


# -- Direct disk helpers ------------------------------------------------------


def _physical_path(disk_index: int) -> str:
    return rf"\\.\PhysicalDrive{disk_index}"


def _volume_path(letter: str) -> str:
    return rf"\\.\{letter}:"


def _read_physical(disk_index: int, offset: int, length: int) -> bytes:
    with RawHandle.open(_physical_path(disk_index), write=False) as h:
        h.seek(offset)
        return h.read(length)


def read_mbr_and_area(disk_index: int, *, disk_bytes: int, partition_offset: int | None = None,
                      partition_size: int | None = None) -> tuple[bytes, bytes, bf.VolumeFacts]:
    """Read and validate the MBR and the 24-sector boot area of the single partition."""
    mbr = _read_physical(disk_index, 0, bf.MBR_BYTES)
    facts_mbr = bf.parse_mbr(mbr, disk_bytes=disk_bytes)
    area = _read_physical(disk_index, facts_mbr.start_bytes, bf.AREA_BYTES)
    facts = bf.inspect(mbr, area, disk_bytes=disk_bytes)
    if partition_offset is not None and partition_size is not None:
        bf.check_os_geometry(facts, partition_offset=partition_offset, partition_size=partition_size)
    return mbr, area, facts


def read_card_state(card: CardInfo, volume: VolumeInfo) -> tuple[bf.VolumeFacts, bytes, bytes]:
    if not is_admin():
        raise NotAdminError("查看/写入引导区需要管理员权限。")
    if card.bytes_per_sector not in (0, 512):
        raise DiskError(f"这张卡的逻辑扇区大小是 {card.bytes_per_sector} 字节；本工具只支持 512 字节扇区。")
    if len(card.volumes) != 1:
        raise DiskError("本工具只支持单分区卡；这张卡有多个分区。")
    try:
        mbr, area, facts = read_mbr_and_area(
            card.disk_index, disk_bytes=card.size,
            partition_offset=volume.partition_offset, partition_size=volume.partition_size,
        )
    except bf.BootFlagError as exc:
        raise DiskError(exc.message) from exc
    return facts, mbr, area


# -- Backups ------------------------------------------------------------------


def default_backup_root() -> Path:
    base = os.environ.get("LOCALAPPDATA") or os.environ.get("USERPROFILE") or str(Path.home())
    return Path(base) / "R5BootInjector" / "backups"


def _backup_name(card: CardInfo, action: str) -> str:
    stamp = _dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    safe_model = "".join(c if c.isalnum() else "_" for c in (card.model or "card"))[:24]
    return f"{stamp}-{action}-disk{card.disk_index}-{safe_model}"


def _write_backup(path: Path, card: CardInfo, volume: VolumeInfo, mbr: bytes, plan: bf.Plan) -> None:
    (path / "mbr.before.bin").write_bytes(mbr)
    (path / "bootarea.before.bin").write_bytes(plan.before_area)
    (path / "bootarea.after.bin").write_bytes(plan.after_area)
    manifest = {
        "tool": APP_NAME,
        "version": APP_VERSION,
        "created": _dt.datetime.now().isoformat(timespec="seconds"),
        "action": plan.kind,
        "card": {
            "disk_index": card.disk_index,
            "model": card.model,
            "serial": card.serial,
            "size": card.size,
            "interface": card.interface,
            "media_type": card.media_type,
            "bytes_per_sector": card.bytes_per_sector,
        },
        "volume": {
            "letter": volume.letter,
            "filesystem": volume.filesystem,
            "label": volume.label,
            "partition_offset": volume.partition_offset,
            "partition_size": volume.partition_size,
        },
        "plan": plan.to_dict(),
        "files": {
            "mbr.before.bin": bf.sha256(mbr),
            "bootarea.before.bin": bf.sha256(plan.before_area),
            "bootarea.after.bin": bf.sha256(plan.after_area),
        },
    }
    (path / "manifest.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


# -- The actual write ---------------------------------------------------------


@dataclass
class ActionResult:
    action: str
    wrote: bool
    backup: Path | None
    facts: bf.VolumeFacts
    writes: int
    message: str


def _same_boot_area(a: bytes, b: bytes, filesystem: str) -> bool:
    if filesystem != bf.EXFAT:
        return a == b
    if len(a) != len(b):
        return False
    for i in range(len(a)):
        if i in bf.EXFAT_DYNAMIC or i in {bf.EXFAT_REGION_BYTES + x for x in bf.EXFAT_DYNAMIC}:
            continue
        if a[i] != b[i]:
            return False
    return True


def apply_card_action(card: CardInfo, volume: VolumeInfo, action: str, *, backup_root: Path | None = None) -> ActionResult:
    """Inject or clear R5 boot markers on one volume, with backup and readback."""
    if action not in ("inject", "clear"):
        raise DiskError("内部错误：未知操作。")
    if not is_admin():
        raise NotAdminError("写入引导区需要管理员权限。请点击“以管理员身份重新启动”。")
    if len(card.volumes) != 1 or volume.letter != card.volumes[0].letter:
        raise DiskError("内部错误：卡信息与所选卷不一致。")
    if not volume.letter or len(volume.letter) != 1:
        raise DiskError("这张卡没有盘符，无法锁定并写入。请先在 Windows 中为它分配盘符。")
    if card.bytes_per_sector not in (0, 512):
        raise DiskError(f"逻辑扇区大小 {card.bytes_per_sector} 字节；只支持 512 字节扇区。")

    # Validate the card before locking; this also catches an unsupported card
    # without ever asking Windows to dismount it.
    facts0, mbr0, area0 = read_card_state(card, volume)
    backup_root = backup_root or default_backup_root()
    vol: RawHandle | None = None
    locked = False
    dismounted = False
    try:
        vol = RawHandle.open(_volume_path(volume.letter), write=True)
        vol.lock()
        locked = True
        vol.dismount()
        dismounted = True

        # The MBR and the partition boot area are re-read while the volume is
        # offline. This prevents writing a different card that replaced it.
        mbr = _read_physical(card.disk_index, 0, bf.MBR_BYTES)
        mbr_facts = bf.parse_mbr(mbr, disk_bytes=card.size)
        area_phys = _read_physical(card.disk_index, mbr_facts.start_bytes, bf.AREA_BYTES)
        vol.seek(0)
        area_vol = vol.read(bf.AREA_BYTES)
        try:
            facts = bf.inspect(mbr, area_vol, disk_bytes=card.size)
        except bf.BootFlagError as exc:
            raise DiskError(exc.message) from exc
        bf.check_os_geometry(facts, partition_offset=volume.partition_offset, partition_size=volume.partition_size)
        if not _same_boot_area(area_phys, area_vol, facts.filesystem):
            raise DiskError("物理磁盘回读与卷句柄读到的引导区不一致；为避免写错分区，已中止。请重插卡后重试。")

        plan = bf.plan_inject(mbr, area_vol, disk_bytes=card.size) if action == "inject" else bf.plan_clear(mbr, area_vol, disk_bytes=card.size)
        if not plan.writes_needed:
            return ActionResult(action, False, None, facts, 0, "已经是指定状态，无需写入。")
        base_name = _backup_name(card, plan.kind)
        path = backup_root / base_name
        suffix = 1
        while path.exists():
            path = backup_root / f"{base_name}-{suffix}"
            suffix += 1
        path.mkdir(parents=True)
        _write_backup(path, card, volume, mbr, plan)

        for w in plan.writes:
            vol.seek(w.offset)
            vol.write(w.after)
        vol.flush()
        vol.seek(0)
        readback = vol.read(bf.AREA_BYTES)
        problems = bf.verify_readback(plan, mbr, readback, disk_bytes=card.size)
        if problems:
            raise DiskError("写入后的回读校验失败：\n" + "\n".join(problems) + f"\n备份已保存在：{path}")
        new_facts = bf.inspect(mbr, readback, disk_bytes=card.size)
        return ActionResult(
            action, True, path, new_facts, len(plan.writes),
            "引导标记已写入并通过回读校验。" if action == "inject" else "引导标记已清除并通过回读校验。",
        )
    except bf.BootFlagError as exc:
        raise DiskError(exc.message) from exc
    finally:
        if vol is not None:
            if locked:
                vol.unlock()
            vol.close()


# -- Small display helpers ----------------------------------------------------


def format_size(n: int) -> str:
    if n <= 0:
        return "?"
    units = ["B", "KB", "MB", "GB", "TB"]
    value = float(n)
    for unit in units:
        if value < 1024 or unit == units[-1]:
            if unit == "B":
                return f"{int(value)} {unit}"
            return f"{value:.2f} {unit}"
        value /= 1024
    return f"{n} B"
