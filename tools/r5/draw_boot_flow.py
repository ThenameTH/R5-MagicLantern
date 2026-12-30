#!/usr/bin/env python3
"""Draw the EOS R5 (2.2.1) + Magic Lantern boot flowchart (PNG + SVG)."""
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import FancyBboxPatch, FancyArrowPatch, Polygon, Rectangle

OUT = Path(__file__).resolve().parents[2] / "docs" / "r5"

plt.rcParams["font.sans-serif"] = ["Microsoft YaHei", "SimHei", "DengXian"]
plt.rcParams["font.family"] = "sans-serif"
plt.rcParams["axes.unicode_minus"] = False

BG = "#f7f9fc"
TEXT = "#172033"
BLUE = ("#dbeafe", "#2563eb")
TEAL = ("#ccfbf1", "#0f766e")
GREEN = ("#dcfce7", "#15803d")
ORANGE = ("#ffedd5", "#c2410c")
YELLOW = ("#fef9c3", "#a16207")
NOTE = ("#eef2f7", "#64748b")
ARROW = "#475569"

fig, ax = plt.subplots(figsize=(18, 24), dpi=130)
fig.patch.set_facecolor(BG)
ax.set_facecolor(BG)
ax.set_xlim(0, 100)
ax.set_ylim(-13, 172)
ax.axis("off")

ax.text(50, 168.5, "EOS R5（固件 2.2.1）+ Magic Lantern 启动流程图", ha="center", va="center",
        fontsize=25, fontweight="bold", color=TEXT)
ax.text(50, 163.8, "机身 BootDisk 设置 → SD 卡引导标记 → AUTOEXEC.BIN → ML 与 Canon 固件并行", ha="center", va="center",
        fontsize=13.5, color="#4b5563")


def box(x, y, w, h, text, colors, fontsize=12.0, bold=False, linespacing=1.32):
    fill, edge = colors
    patch = FancyBboxPatch((x - w / 2, y - h / 2), w, h,
                           boxstyle="round,pad=0,rounding_size=0.8",
                           linewidth=1.8, edgecolor=edge, facecolor=fill, zorder=2)
    ax.add_patch(patch)
    ax.text(x, y, text, ha="center", va="center", fontsize=fontsize,
            color=TEXT, fontweight=("bold" if bold else "medium"), linespacing=linespacing, zorder=3)
    return patch


def diamond(x, y, w, h, text, fontsize=12.5):
    fill, edge = YELLOW
    pts = [(x, y + h / 2), (x + w / 2, y), (x, y - h / 2), (x - w / 2, y)]
    ax.add_patch(Polygon(pts, closed=True, facecolor=fill, edgecolor=edge, linewidth=1.8, zorder=2))
    ax.text(x, y, text, ha="center", va="center", fontsize=fontsize, fontweight="bold",
            color=TEXT, linespacing=1.25, zorder=3)


def arrow(a, b, label=None, label_offset=(0, 0), both_style="-|>", lw=1.9, color=ARROW, style=None, connection="arc3,rad=0"):
    ax.add_patch(FancyArrowPatch(a, b, arrowstyle=both_style, mutation_scale=18,
                                 linewidth=lw, color=color, shrinkA=0, shrinkB=0,
                                 connectionstyle=connection, zorder=1,
                                 linestyle=(style or "-")))
    if label:
        ax.text((a[0] + b[0]) / 2 + label_offset[0], (a[1] + b[1]) / 2 + label_offset[1], label,
                ha="center", va="center", fontsize=12, fontweight="bold", color="#7c2d12",
                bbox=dict(facecolor=BG, edgecolor="none", pad=1.2), zorder=4)


# Legend
lx, ly = 69, 151
ax.add_patch(Rectangle((lx, 143.8), 28, 18.2, facecolor="#ffffff", edgecolor="#cbd5e1", linewidth=1.0, zorder=1))
ax.text(lx + 1.2, 158.8, "图例", fontsize=11.5, fontweight="bold", color=TEXT, va="center")
legend = [
    (BLUE, "硬件 / ROM / 原厂固件"),
    (TEAL, "引导检查 / SD 卡"),
    (GREEN, "ML 加载与运行"),
    (ORANGE, "Canon 原厂启动"),
]
for i, (colors, text) in enumerate(legend):
    yy = 154.8 - i * 3.0
    ax.add_patch(Rectangle((lx + 1.2, yy - 0.9), 2.2, 1.8, facecolor=colors[0], edgecolor=colors[1], linewidth=1.0))
    ax.text(lx + 4.6, yy, text, fontsize=10.2, color=TEXT, va="center")

# Main column geometry
CX = 36
BW = 52
DW = 46

# Main nodes: (center_y, height)
S1 = box(CX, 153, BW, 8, "上电 / 复位\n电源开关 ON、电池供电", BLUE)
S2 = box(CX, 141, BW, 8, "Boot ROM → 基础硬件初始化\n进入 Canon Bootloader（DIGIC X / CPU0）", BLUE)
S3 = box(CX, 129, BW, 8, "读取机身 BootDisk 设置\n位于机身 NVRAM / BootInfo，不在 SD 卡上", TEAL)
D1 = diamond(CX, 115, DW, 12, "BootDisk\n已开启？")
S4 = box(CX, 100.5, BW, 9, "检查 SD 启动卡的 MBR / 引导区\nEOS_DEVELOP + BOOTDISK 标记是否有效", TEAL, fontsize=11.6)
D2 = diamond(CX, 85.5, DW, 12, "标记有效？")
S5 = box(CX, 70.5, BW, 9, "在 SD 卡根目录查找 AUTOEXEC.BIN\n启动卡是 SD；CFexpress 不参与 AUTOEXEC 引导", TEAL, fontsize=11.6)
D3 = diamond(CX, 55.5, DW, 12, "AUTOEXEC.BIN\n存在且可加载？")
S6 = box(CX, 40.5, BW, 10, "Canon Bootloader 加载 AUTOEXEC.BIN 到 RAM\n并跳转 ML 入口（该启动缓冲约 0x4080_0000）", GREEN, fontsize=11.6)
S7 = box(CX, 25.5, BW, 11, "ML 早期启动：重定位 / 修补 Canon 入口\n预留 ML 内存，挂钩 create_init_task\n（R5 RESTARTSTART = 0x1994B0）", GREEN, fontsize=11.4)
S8 = box(CX, 9.5, BW, 13, "Canon cstart / DryOS 启动 → ML my_init_task\npre_init → Canon init_task（硬件 / 驱动 / OS）\n→ post_init（创建 ML 任务、菜单、钩子、功能）", GREEN, fontsize=11.2)
S9 = box(CX, -5.0, BW, 8, "Canon 固件 + ML 并行运行\n正常取景 / 拍摄；按 Trash 打开 ML 菜单", BLUE, fontsize=11.8)

# Main flow arrows
for a, b in [
    ((CX, 149), (CX, 145)),
    ((CX, 137), (CX, 133)),
    ((CX, 125), (CX, 121)),
    ((CX, 109), (CX, 105)),
    ((CX, 96), (CX, 91.5)),
    ((CX, 79.5), (CX, 75)),
    ((CX, 66), (CX, 61.5)),
    ((CX, 49.5), (CX, 45.5)),
    ((CX, 35.5), (CX, 31)),
    ((CX, 20), (CX, 16)),
    ((CX, 3), (CX, -1)),
]:
    arrow(a, b)
for y, label_y in [(107, 107), (77.3, 77.3), (47.5, 47.5)]:
    ax.text(CX + 2.2, label_y, "是", fontsize=12, fontweight="bold", color="#166534",
            bbox=dict(facecolor=BG, edgecolor="none", pad=1.0), zorder=4)

# Failure branches
FX = 82.5
FW = 29
F1 = box(FX, 115, FW, 11, "Canon 原厂启动\nBootDisk 未开启\n不加载 ML", ORANGE, fontsize=11.2)
F2 = box(FX, 85.5, FW, 11, "Canon 原厂启动\nBootDisk 仍开启，但卡标记无效\n不加载 ML", ORANGE, fontsize=10.8)
F3 = box(FX, 55.5, FW, 11, "Canon 原厂启动\nAUTOEXEC.BIN 缺失 / 加载失败\n不加载 ML", ORANGE, fontsize=10.8)
arrow((CX + DW / 2, 115), (FX - FW / 2, 115), "否", (0, 2.5))
arrow((CX + DW / 2, 85.5), (FX - FW / 2, 85.5), "否", (0, 2.5))
arrow((CX + DW / 2, 55.5), (FX - FW / 2, 55.5), "否", (0, 2.5))

# Recovery note panel (right lower)
NX = 82.5
NW = 29
NY0, NY1 = -8.8, 43.0
ax.add_patch(FancyBboxPatch((NX - NW / 2, NY0), NW, NY1 - NY0,
                            boxstyle="round,pad=0,rounding_size=1.0",
                            facecolor=NOTE[0], edgecolor=NOTE[1], linewidth=1.8, zorder=2))
notes = [
    ("关键点", 12.8, "bold", 39.5),
    ("• BootDisk 是机身持久设置；", 9.2, "medium", 34.5),
    ("  相机格式化只清除卡上标记，", 9.2, "medium", 30.8),
    ("  不会关闭 BootDisk。", 9.2, "medium", 27.1),
    ("• 格式化后恢复：放回", 9.2, "medium", 21.0),
    ("  AUTOEXEC.BIN + ML/，再用", 9.2, "medium", 17.3),
    ("  引导注入器写回两个标记。", 9.2, "medium", 13.6),
    ("• 移除 / 改名 AUTOEXEC.BIN 可回原厂；", 9.2, "medium", 7.5),
    ("  BootDisk 仍保持开启。", 9.2, "medium", 3.8),
    ("• ML 在 Bootloader 阶段加载，与 Canon", 9.2, "medium", -2.3),
    ("  固件并行；AUTOEXEC 必须匹配 R5 2.2.1。", 9.2, "medium", -6.0),
]
for text, size, weight, yy in notes:
    ax.text(NX - NW / 2 + 1.6, yy, text, fontsize=size, fontweight=weight,
            color=TEXT, ha="left", va="center", zorder=3)

# Bottom source note
ax.text(6, -11.6, "依据：R5 2.2.1 BootInfo / BootDisk 标志、SD 引导标记、AUTOEXEC.BIN 加载，以及 Magic Lantern boot-d678.c 的 my_init_task / pre_init / Canon init_task / post_init 顺序。",
        fontsize=8.6, color="#64748b", ha="left", va="center")
ax.text(94, -11.6, "只读研究图 · 2026-12-30", fontsize=8.6, color="#64748b", ha="right", va="center")

fig.subplots_adjust(left=0.012, right=0.988, top=0.985, bottom=0.012)
png = OUT / "r5-boot-flowchart.png"
svg = OUT / "r5-boot-flowchart.svg"
fig.savefig(png, dpi=150, facecolor=fig.get_facecolor(), bbox_inches="tight", pad_inches=0.25)
fig.savefig(svg, facecolor=fig.get_facecolor(), bbox_inches="tight", pad_inches=0.25)
print(png)
print(svg)
