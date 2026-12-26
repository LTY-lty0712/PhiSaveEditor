#!/usr/bin/env python3
"""生成 PhiSave 图标（纯标准库，不依赖 Pillow）。

紫色圆角方块 + 白色菱形，和界面左上角的 brand-mark、favicon 一致。
输出：
  packaging/phisave.png   256x256  Linux 桌面图标
  mobile/icon.png         512x512  Android / iOS 应用图标
  mobile/icon.png-<变体>-<尺寸>.png
      Briefcase 需要的多尺寸变体：square（常规）、round（圆形）、
      adaptive（Android 自适应图标前景，透明底 + 白色菱形）

用法：python tools/gen_icon.py
"""
import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BG = (0x8B, 0x5C, 0xF6)     # #8b5cf6
FG = (0xFF, 0xFF, 0xFF)


def _png(w: int, h: int, rows: list) -> bytes:
    raw = b"".join(b"\x00" + bytes(r) for r in rows)

    def chunk(tag: bytes, data: bytes) -> bytes:
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(raw, 9))
        + chunk(b"IEND", b"")
    )


def _inside_background(u: float, v: float, shape: str) -> bool:
    """u, v ∈ [-1, 1]；不同形状的背景裁切。"""
    if shape == "adaptive":
        return False  # 自适应图标只要前景，背景交给系统/主题色
    if shape == "round":
        return u * u + v * v <= 1.0
    # 圆角矩形
    r = 0.42
    au, av = abs(u), abs(v)
    if au <= 1 - r or av <= 1 - r:
        return au <= 1 and av <= 1
    du, dv = au - (1 - r), av - (1 - r)
    return du * du + dv * dv <= r * r


def render(size: int, shape: str = "square") -> bytes:
    """2x2 超采样做边缘平滑。"""
    diamond_half = 0.62 if shape != "adaptive" else 0.46
    rows = []
    for y in range(size):
        row = bytearray()
        for x in range(size):
            acc_bg = 0
            acc_fg = 0
            for sy in (0.25, 0.75):
                for sx in (0.25, 0.75):
                    u = (x + sx) / size * 2 - 1
                    v = (y + sy) / size * 2 - 1
                    bg = _inside_background(u, v, shape)
                    if bg:
                        acc_bg += 1
                    if abs(u) + abs(v) <= diamond_half:
                        acc_fg += 1
            total = 4
            if acc_bg == 0 and acc_fg == 0:
                row += bytes((0, 0, 0, 0))
                continue
            t = y / max(1, size - 1)
            bgc = tuple(int(c * (1.0 - 0.12 * t)) for c in BG)
            if acc_fg == 0:
                rgb, alpha = bgc, int(255 * acc_bg / total)
            elif acc_bg == 0:
                # 自适应前景：白菱形 + 透明底
                rgb, alpha = FG, int(255 * acc_fg / total)
            else:
                fg_ratio = acc_fg / acc_bg
                rgb = tuple(int(bgc[i] * (1 - fg_ratio) + FG[i] * fg_ratio) for i in range(3))
                alpha = int(255 * acc_bg / total)
            row += bytes((rgb[0], rgb[1], rgb[2], alpha))
        rows.append(row)
    return _png(size, size, rows)


def main() -> None:
    targets = [
        (os.path.join(ROOT, "packaging", "phisave.png"), 256, "square"),
        (os.path.join(ROOT, "mobile", "icon.png"), 512, "square"),
    ]
    for variant, sizes in (
        ("square", (48, 72, 96, 144, 192, 320, 480, 640, 960, 1280)),
        ("round", (48, 72, 96, 144, 192)),
        ("adaptive", (108, 162, 216, 324, 432)),
    ):
        for size in sizes:
            targets.append(
                (os.path.join(ROOT, "mobile", f"icon.png-{variant}-{size}.png"), size, variant)
            )
    for path, size, shape in targets:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(render(size, shape))
        print(f"[OK] {os.path.relpath(path, ROOT)} ({size}x{size} {shape})")


if __name__ == "__main__":
    main()
