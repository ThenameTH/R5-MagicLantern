#!/usr/bin/env python3
"""R5 ML Boot Injector - Windows GUI.

Re-applies the Canon EOS R5 (2.2.1) boot markers after a camera format. It
writes only the MBR-validated partition boot area: EOS_DEVELOP / BOOTDISK and,
for exFAT, the main/backup checksum sectors. The MBR and all data are untouched.
"""
from __future__ import annotations

import ctypes
import datetime as _dt
import os
from pathlib import Path
import sys
import tkinter as tk
from tkinter import font as tkfont
from tkinter import messagebox, scrolledtext, ttk

import r5bootflags as bf
import winraw as wr

APP_TITLE = "EOS R5 ML 引导注入器"
APP_VERSION = wr.APP_VERSION


def _resource(name: str) -> Path:
    base = Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parent))
    return base / name


def _enable_dpi_awareness() -> None:
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(1)
    except Exception:
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except Exception:
            pass


class App:
    def __init__(self, root: tk.Tk) -> None:
        self.root = root
        self.admin = wr.is_admin()
        self.rows: dict[str, dict] = {}
        self.backup_root = wr.default_backup_root()

        root.title(f"{APP_TITLE} v{APP_VERSION}")
        root.geometry("1040x680")
        root.minsize(900, 560)
        try:
            icon = _resource("assets.ico")
            if icon.exists():
                root.iconbitmap(default=str(icon))
        except Exception:
            pass

        style = ttk.Style()
        try:
            style.theme_use("vista")
        except tk.TclError:
            pass
        try:
            default_font = tkfont.nametofont("TkDefaultFont")
            default_font.configure(family="Microsoft YaHei UI", size=10)
            tkfont.nametofont("TkTextFont").configure(family="Microsoft YaHei UI", size=10)
            tkfont.nametofont("TkHeadingFont").configure(family="Microsoft YaHei UI", size=10, weight="bold")
        except Exception:
            pass
        style.configure("Treeview", rowheight=29)
        style.configure("Treeview.Heading", font=("Microsoft YaHei UI", 10, "bold"))
        style.configure("Title.TLabel", font=("Microsoft YaHei UI", 18, "bold"))
        style.configure("Sub.TLabel", foreground="#555555")
        style.configure("Warn.TLabel", foreground="#9a4b00")
        style.configure("Good.TLabel", foreground="#176b36")
        style.configure("Danger.TLabel", foreground="#a32626")
        style.configure("Action.TButton", font=("Microsoft YaHei UI", 10, "bold"), padding=(14, 7))

        self._build_ui()
        self.root.after(150, self.refresh)

    # -- UI construction -----------------------------------------------------

    def _build_ui(self) -> None:
        top = ttk.Frame(self.root, padding=(18, 14, 18, 6))
        top.pack(fill="x")
        ttk.Label(top, text="EOS R5 ML 引导注入器", style="Title.TLabel").pack(anchor="w")
        ttk.Label(
            top,
            text="相机格式化后，重新写入 EOS_DEVELOP / BOOTDISK 引导标记（FAT32 / exFAT，仅 512 字节扇区）",
            style="Sub.TLabel",
        ).pack(anchor="w", pady=(3, 0))

        admin_text = "管理员权限：已获取" if self.admin else "管理员权限：未获取（只能查看列表；注入/清除需要管理员）"
        self.admin_label = ttk.Label(top, text=admin_text, style="Good.TLabel" if self.admin else "Danger.TLabel")
        self.admin_label.pack(anchor="w", pady=(6, 0))

        warn = ttk.Frame(self.root, padding=(18, 0, 18, 8))
        warn.pack(fill="x")
        ttk.Label(
            warn,
            text=(
                "使用前：关闭资源管理器、图片查看器等占用卡的窗口。写入时 Windows 会临时卸载该卷；"
                "成功后请拔出重插 SD 卡。相机必须已经开启 BootDisk（此前装过 ML 即可），本工具不改相机设置。"
            ),
            style="Warn.TLabel", wraplength=990, justify="left",
        ).pack(anchor="w")

        list_frame = ttk.Frame(self.root, padding=(18, 0, 18, 6))
        list_frame.pack(fill="both", expand=True)
        columns = ("letter", "fs", "size", "label", "model", "device", "state")
        headings = ("盘符", "文件系统", "容量", "卷标", "型号", "设备", "引导状态")
        widths = (58, 90, 100, 140, 250, 135, 140)
        self.tree = ttk.Treeview(list_frame, columns=columns, show="headings", selectmode="browse", height=7)
        for col, heading, width in zip(columns, headings, widths):
            self.tree.heading(col, text=heading)
            self.tree.column(col, width=width, minwidth=width, anchor="w", stretch=col == "model")
        self.tree.tag_configure("ok", foreground="#176b36")
        self.tree.tag_configure("warn", foreground="#9a4b00")
        self.tree.tag_configure("bad", foreground="#8a8a8a")
        self.tree.tag_configure("admin", foreground="#7a4d9e")
        self.tree.pack(side="left", fill="both", expand=True)
        yscroll = ttk.Scrollbar(list_frame, orient="vertical", command=self.tree.yview)
        yscroll.pack(side="right", fill="y")
        self.tree.configure(yscrollcommand=yscroll.set)
        self.tree.bind("<<TreeviewSelect>>", self._on_select)
        self.tree.bind("<Double-1>", lambda _e: None)

        # Action bar
        bar = ttk.Frame(self.root, padding=(18, 8, 18, 4))
        bar.pack(fill="x")
        self.refresh_btn = ttk.Button(bar, text="刷新卡列表", command=self.refresh)
        self.refresh_btn.pack(side="left")
        self.inject_btn = ttk.Button(bar, text="注入引导标记", style="Action.TButton", command=self.inject)
        self.inject_btn.pack(side="left", padx=(12, 0))
        self.clear_btn = ttk.Button(bar, text="清除引导标记", command=self.clear_markers)
        self.clear_btn.pack(side="left", padx=(8, 0))
        self.elevate_btn = ttk.Button(bar, text="以管理员身份重新启动", command=self.elevate)
        if not self.admin:
            self.elevate_btn.pack(side="left", padx=(8, 0))
        self.backup_btn = ttk.Button(bar, text="打开备份目录", command=self.open_backups)
        self.backup_btn.pack(side="left", padx=(8, 0))

        # Info + backups line
        info = ttk.Frame(self.root, padding=(18, 4, 18, 4))
        info.pack(fill="x")
        ttk.Label(
            info,
            text=(
                "本工具只修复引导标记，不会复制/删除照片、R5LUTS 或 ML 文件。格式化后请把 AUTOEXEC.BIN 和 "
                "ML 文件夹复制回卡根目录。备份保存在："
            ),
            style="Sub.TLabel", wraplength=990, justify="left",
        ).pack(anchor="w")
        self.backup_label = ttk.Label(info, text=str(self.backup_root), style="Sub.TLabel")
        self.backup_label.pack(anchor="w")

        # Log
        log_frame = ttk.Frame(self.root, padding=(18, 4, 18, 8))
        log_frame.pack(fill="both", expand=False)
        ttk.Label(log_frame, text="操作记录").pack(anchor="w")
        self.log_text = scrolledtext.ScrolledText(
            log_frame, height=9, wrap="word", font=("Consolas", 9),
            bg="#fbfbfb", relief="solid", borderwidth=1, state="disabled",
        )
        self.log_text.pack(fill="both", expand=True, pady=(3, 0))

        self.status_var = tk.StringVar(value="正在初始化…")
        status = ttk.Label(self.root, textvariable=self.status_var, style="Sub.TLabel", padding=(18, 0, 18, 8))
        status.pack(fill="x")

        self.root.protocol("WM_DELETE_WINDOW", self.root.destroy)
        self._log("就绪。请选择 SD 卡后点击“注入引导标记”。")
        self._update_actions()

    # -- Utility -------------------------------------------------------------

    def _log(self, message: str) -> None:
        stamp = _dt.datetime.now().strftime("%H:%M:%S")
        self.log_text.configure(state="normal")
        self.log_text.insert("end", f"[{stamp}] {message}\n")
        self.log_text.see("end")
        self.log_text.configure(state="disabled")

    def _set_status(self, text: str) -> None:
        self.status_var.set(text)
        self.root.update_idletasks()

    def _selected_row(self) -> dict | None:
        selection = self.tree.selection()
        if not selection:
            return None
        return self.rows.get(selection[0])

    def _update_actions(self) -> None:
        row = self._selected_row()
        can_inject = bool(self.admin and row and row.get("ok") and row["state"] in ("未注入", "部分注入"))
        can_clear = bool(self.admin and row and row.get("ok") and row["state"] in ("已注入", "部分注入"))
        self.inject_btn.configure(state="normal" if can_inject else "disabled")
        self.clear_btn.configure(state="normal" if can_clear else "disabled")
        if self.root.winfo_exists() and row and row.get("ok"):
            self._set_status(
                f"已选择 {row['letter']}: {row['state']}（{row['fs']}，{row['model']}）"
            )
        elif not self.admin:
            self._set_status("未获取管理员权限：可以查看卡列表，但不能写入。请点击“以管理员身份重新启动”。")
        else:
            self._set_status("请选择一张可移动卡。")

    def _on_select(self, _event=None) -> None:
        self._update_actions()

    # -- Card listing --------------------------------------------------------

    def refresh(self) -> None:
        self.refresh_btn.configure(state="disabled")
        self.inject_btn.configure(state="disabled")
        self.clear_btn.configure(state="disabled")
        self._set_status("正在检测可移动卡…")
        try:
            cards = wr.list_removable_cards()
        except Exception as exc:
            self._log(f"检测失败：{exc}")
            messagebox.showerror("检测失败", str(exc), parent=self.root)
            cards = []
        self.tree.delete(*self.tree.get_children())
        self.rows.clear()
        if not cards:
            self._log("未检测到可移动卡。请插入 SD 卡并点击“刷新卡列表”。")
        for card in cards:
            self._add_card(card)
        if cards:
            children = self.tree.get_children()
            if children:
                self.tree.selection_set(children[0])
                self.tree.focus(children[0])
        self.refresh_btn.configure(state="normal")
        self._update_actions()
        if cards:
            self._log(f"检测到 {len(cards)} 张可移动卡。")

    def _add_card(self, card: wr.CardInfo) -> None:
        volumes = card.volumes
        letter_text = ", ".join(f"{v.letter}:" for v in volumes) if volumes else "无盘符"
        fs_text = volumes[0].filesystem if len(volumes) == 1 else "—"
        label_text = volumes[0].label if len(volumes) == 1 else "—"
        state, ok, tag, reason = "需管理员", False, "admin", "需要管理员权限读取引导区状态"
        details = None

        if len(volumes) != 1:
            state, tag, reason = ("无盘符" if not volumes else "多分区（不支持）"), "bad", "本工具只支持单分区卡"
        elif not self.admin:
            pass
        elif card.bytes_per_sector not in (0, 512):
            state, tag, reason = "不支持（扇区大小）", "bad", f"{card.bytes_per_sector} 字节扇区"
        else:
            try:
                facts, mbr, area = wr.read_card_state(card, volumes[0])
                details = (facts, mbr, area)
                state = facts.state_text
                ok = True
                tag = "ok" if state == "已注入" else ("warn" if state == "部分注入" else "warn")
                reason = ""
            except Exception as exc:
                state, tag, reason = "不支持", "bad", str(exc)

        iid = str(card.disk_index)
        values = (
            letter_text,
            fs_text,
            wr.format_size(volumes[0].size if len(volumes) == 1 else card.size),
            label_text,
            card.model,
            f"PhysicalDrive{card.disk_index}",
            state,
        )
        self.tree.insert("", "end", iid=iid, values=values, tags=(tag,))
        self.rows[iid] = {
            "card": card, "volume": volumes[0] if len(volumes) == 1 else None,
            "letter": letter_text, "fs": fs_text, "model": card.model,
            "state": state, "ok": ok, "reason": reason, "details": details,
        }
        if reason:
            self._log(f"{letter_text} / {card.model}: {state} — {reason}")

    # -- Actions -------------------------------------------------------------

    def elevate(self) -> None:
        try:
            wr.relaunch_as_admin()
        except Exception as exc:
            messagebox.showerror("管理员权限", str(exc), parent=self.root)
            return
        self.root.destroy()

    def open_backups(self) -> None:
        try:
            wr.open_folder(self.backup_root)
        except Exception as exc:
            messagebox.showerror("打开备份目录", str(exc), parent=self.root)

    def _confirm(self, action: str, row: dict) -> bool:
        card: wr.CardInfo = row["card"]
        volume: wr.VolumeInfo = row["volume"]
        if action == "inject":
            title = "确认注入引导标记"
            what = (
                "将向这张卡写入 EOS_DEVELOP 和 BOOTDISK，并重新计算 exFAT 校验和。\n"
                "写入前会自动备份引导区；不会修改照片、LUT、ML 文件或分区表。"
            )
        else:
            title = "确认清除引导标记"
            what = (
                "将清除这张卡上的 EOS_DEVELOP / BOOTDISK，并重新计算 exFAT 校验和。\n"
                "清除后该卡不再被 R5 当作 ML 引导卡；不会删除照片或文件。"
            )
        text = (
            f"卡：{volume.letter}:  {card.model}\n"
            f"容量：{wr.format_size(card.size)}    文件系统：{volume.filesystem}\n"
            f"设备：PhysicalDrive{card.disk_index}    卷标：{volume.label or '(无)'}\n\n"
            f"{what}\n\n"
            "写入时 Windows 会临时卸载该卷；成功后请拔出并重新插入 SD 卡。\n"
            "确定继续吗？"
        )
        return messagebox.askyesno(title, text, icon="warning", parent=self.root)

    def _run_action(self, action: str) -> None:
        row = self._selected_row()
        if not row or not row.get("ok"):
            messagebox.showwarning("未选择卡", "请先选择一张有效的可移动卡。", parent=self.root)
            return
        if not self.admin:
            messagebox.showwarning("需要管理员", "请先点击“以管理员身份重新启动”。", parent=self.root)
            return
        if action == "inject" and row["state"] == "已注入":
            messagebox.showinfo("无需操作", "这张卡已经同时有 EOS_DEVELOP 和 BOOTDISK。", parent=self.root)
            return
        if action == "clear" and row["state"] == "未注入":
            messagebox.showinfo("无需操作", "这张卡上没有 EOS_DEVELOP/BOOTDISK。", parent=self.root)
            return
        if not self._confirm(action, row):
            return
        card: wr.CardInfo = row["card"]
        volume: wr.VolumeInfo = row["volume"]
        self.inject_btn.configure(state="disabled")
        self.clear_btn.configure(state="disabled")
        self.refresh_btn.configure(state="disabled")
        self._set_status(f"正在处理 {volume.letter}:，请稍候（会锁定/卸载卷）…")
        self._log(f"开始 {('注入引导标记' if action == 'inject' else '清除引导标记')}：{volume.letter}: / {card.model}")
        try:
            result = wr.apply_card_action(card, volume, action)
        except Exception as exc:
            self._log(f"失败：{exc}")
            messagebox.showerror("操作失败", str(exc), parent=self.root)
            self.refresh_btn.configure(state="normal")
            self._update_actions()
            return
        if result.wrote:
            self._log(f"成功：{result.message} 写了 {result.writes} 个扇区；备份：{result.backup}")
            extra = f"\n\n备份目录：\n{result.backup}" if result.backup else ""
            messagebox.showinfo(
                "完成",
                f"{result.message}\n\n请拔出 SD 卡，再重新插入读卡器/相机。{extra}",
                parent=self.root,
            )
        else:
            self._log(result.message)
            messagebox.showinfo("无需操作", result.message, parent=self.root)
        self.refresh_btn.configure(state="normal")
        # The volume may disappear while dismounted; a short delay lets
        # Windows settle before re-enumerating.
        self.root.after(600, self.refresh)

    def inject(self) -> None:
        self._run_action("inject")

    def clear_markers(self) -> None:
        self._run_action("clear")


def main() -> int:
    if "--version" in sys.argv:
        print(f"EOS R5 ML Boot Injector v{APP_VERSION}")
        return 0
    _enable_dpi_awareness()
    root = tk.Tk()
    App(root)
    root.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
