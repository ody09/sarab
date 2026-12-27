"""Generate Sarab's multi-size brand icon (`assets/sarab.ico`) and preview PNG.

Run: `python tools/gen_icon.py`
Creates a 256x256 supersampled RGBA master, writes `assets/sarab-icon-preview.png`
plus multi-resolution PNG-compressed `assets/sarab.ico` (16, 24, 32, 48, 64, 256),
and renders C header pixel array `assets/sarab_icon_rgba.h` for crisp Win32 tray
& window icons without external asset dependencies.
"""

from __future__ import annotations

import math
import os
import struct
import zlib
from pathlib import Path


def clamp(v: float, lo: float = 0.0, hi: float = 1.0) -> float:
    return lo if v < lo else (hi if v > hi else v)


def smoothstep(edge0: float, edge1: float, x: float) -> float:
    t = clamp((x - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)


def lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def mix_rgb(c0: tuple[float, float, float], c1: tuple[float, float, float], t: float) -> tuple[float, float, float]:
    t = clamp(t)
    return (lerp(c0[0], c1[0], t), lerp(c0[1], c1[1], t), lerp(c0[2], c1[2], t))


def over_rgb(dst: tuple[float, float, float], src: tuple[float, float, float], alpha: float) -> tuple[float, float, float]:
    a = clamp(alpha)
    return (dst[0] * (1.0 - a) + src[0] * a, dst[1] * (1.0 - a) + src[1] * a, dst[2] * (1.0 - a) + src[2] * a)


def sd_rounded_box(px: float, py: float, bx: float, by: float, r: float) -> float:
    qx = abs(px) - (bx - r)
    qy = abs(py) - (by - r)
    ox = max(qx, 0.0)
    oy = max(qy, 0.0)
    return math.hypot(ox, oy) + min(max(qx, qy), 0.0) - r


def sample_pixel(u: float, v: float) -> tuple[float, float, float, float]:
    """Evaluate Sarab mirage mark at normalized coords (u, v) in [-1, 1]^2."""
    d_box = sd_rounded_box(u, v, 0.88, 0.88, 0.28)
    edge_px = 0.007
    mask = 1.0 - smoothstep(-edge_px, edge_px, d_box)
    if mask <= 0.001:
        return (0.0, 0.0, 0.0, 0.0)

    # Obsidian glass squircle backdrop (#0B0F17 -> #141E30)
    bg_top = (11.0 / 255.0, 15.0 / 255.0, 23.0 / 255.0)
    bg_bot = (20.0 / 255.0, 30.0 / 255.0, 48.0 / 255.0)
    col = mix_rgb(bg_top, bg_bot, (v + 1.0) * 0.5)

    # Subtle ambient teal radial glow behind horizon
    sun_x, sun_y = 0.0, -0.14
    d_sun = math.hypot(u - sun_x, v - sun_y)
    glow = math.exp(-d_sun * d_sun * 2.8) * 0.34
    col = over_rgb(col, (45.0 / 255.0, 212.0 / 255.0, 191.0 / 255.0), glow)

    # Luminous amber-gold desert sun crescent above the mirage ridge
    sun_r = 0.25
    sun_mask = 1.0 - smoothstep(sun_r - 0.02, sun_r + 0.02, d_sun)
    sun_col = mix_rgb((254.0 / 255.0, 240.0 / 255.0, 138.0 / 255.0), (251.0 / 255.0, 191.0 / 255.0, 36.0 / 255.0), clamp((v - (sun_y - sun_r)) / (2.0 * sun_r)))
    col = over_rgb(col, sun_col, sun_mask * 0.96)

    # Mirage Wave 1 (upper aurora curtain: luminous teal -> sky cyan)
    w1_y = 0.06 + 0.14 * math.sin(u * 3.1 - 0.45) - 0.05 * math.cos(u * 1.9)
    dist_w1 = v - w1_y
    if dist_w1 > -0.18:
        curtain = smoothstep(-0.02, 0.035, dist_w1) * (1.0 - smoothstep(0.08, 0.42, dist_w1))
        wave_col = mix_rgb((94.0 / 255.0, 234.0 / 255.0, 212.0 / 255.0), (56.0 / 255.0, 189.0 / 255.0, 248.0 / 255.0), (u + 0.85) / 1.7)
        col = over_rgb(col, wave_col, curtain * 0.92)
        # Bright crest line
        crest = math.exp(-((dist_w1 - 0.01) / 0.032) ** 2)
        col = over_rgb(col, (204.0 / 255.0, 251.0 / 255.0, 241.0 / 255.0), crest * 0.55)

    # Mirage Dune Silhouette 2 (foreground obsidian-indigo dune with cyan/indigo rim)
    w2_y = 0.30 + 0.12 * math.sin(u * 2.7 + 1.15)
    dist_w2 = v - w2_y
    dune_fill = smoothstep(-0.022, 0.022, dist_w2)
    dune_col = mix_rgb((15.0 / 255.0, 23.0 / 255.0, 42.0 / 255.0), (11.0 / 255.0, 15.0 / 255.0, 23.0 / 255.0), clamp((v - w2_y) * 2.2))
    col = over_rgb(col, dune_col, dune_fill * 0.96)
    rim2 = math.exp(-((dist_w2 - 0.006) / 0.038) ** 2)
    rim2_col = mix_rgb((45.0 / 255.0, 212.0 / 255.0, 191.0 / 255.0), (129.0 / 255.0, 140.0 / 255.0, 248.0 / 255.0), (u + 0.8) / 1.6)
    col = over_rgb(col, rim2_col, rim2 * 0.90)

    # Crisp glass inner border highlight
    rim = math.exp(-((d_box + 0.025) / 0.022) ** 2)
    border_col = mix_rgb((94.0 / 255.0, 234.0 / 255.0, 212.0 / 255.0), (56.0 / 255.0, 189.0 / 255.0, 248.0 / 255.0), (u + v + 2.0) * 0.25)
    col = over_rgb(col, border_col, rim * 0.55)

    return (clamp(col[0]), clamp(col[1]), clamp(col[2]), mask)


def render_size(size: int, ss: int = 3) -> bytes:
    """Render RGBA8 buffer of `size x size` with `ss x ss` supersampling."""
    out = bytearray(size * size * 4)
    inv_ss2 = 1.0 / (ss * ss)
    for y in range(size):
        for x in range(size):
            ar = ag = ab = aa = 0.0
            for sy in range(ss):
                for sx in range(ss):
                    px = (x + (sx + 0.5) / ss) / size * 2.0 - 1.0
                    py = (y + (sy + 0.5) / ss) / size * 2.0 - 1.0
                    r, g, b, a = sample_pixel(px, py)
                    ar += r * a
                    ag += g * a
                    ab += b * a
                    aa += a
            aa *= inv_ss2
            if aa > 1e-4:
                ur = clamp((ar * inv_ss2) / aa)
                ug = clamp((ag * inv_ss2) / aa)
                ub = clamp((ab * inv_ss2) / aa)
            else:
                ur = ug = ub = 0.0
            off = (y * size + x) * 4
            out[off] = int(round(ur * 255.0))
            out[off + 1] = int(round(ug * 255.0))
            out[off + 2] = int(round(ub * 255.0))
            out[off + 3] = int(round(clamp(aa) * 255.0))
    return bytes(out)


def encode_png(size: int, rgba: bytes) -> bytes:
    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    raw_rows = bytearray()
    stride = size * 4
    for y in range(size):
        raw_rows.append(0)  # Filter type None
        raw_rows.extend(rgba[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(raw_rows), level=9)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")


def write_ico(path: Path, png_frames: list[tuple[int, bytes]]) -> None:
    # ICO header: reserved=0, type=1 (icon), count
    header = struct.pack("<HHH", 0, 1, len(png_frames))
    directory = bytearray()
    offset = 6 + 16 * len(png_frames)
    for size, png in png_frames:
        dim = 0 if size >= 256 else size
        directory.extend(struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(png), offset))
        offset += len(png)
    payload = header + bytes(directory) + b"".join(png for _, png in png_frames)
    path.write_bytes(payload)


def main() -> None:
    root = Path(__file__).resolve().parent.parent
    assets = root / "assets"
    assets.mkdir(exist_ok=True)

    sizes = [16, 24, 32, 48, 64, 256]
    frames: list[tuple[int, bytes]] = []
    rgba32 = b""
    png256 = b""
    for sz in sizes:
        ss = 2 if sz >= 256 else 4
        rgba = render_size(sz, ss=ss)
        if sz == 32:
            rgba32 = rgba
        png = encode_png(sz, rgba)
        if sz == 256:
            png256 = png
        frames.append((sz, png))

    write_ico(assets / "sarab.ico", frames)
    (assets / "sarab-icon-preview.png").write_bytes(png256)

    # Also write 32x32 BGRA pixel header for zero-asset fallback in worker/win32_host.c
    bgra_vals: list[str] = []
    for i in range(0, len(rgba32), 4):
        r, g, b, a = rgba32[i], rgba32[i + 1], rgba32[i + 2], rgba32[i + 3]
        bgra = (a << 24) | (r << 16) | (g << 8) | b
        bgra_vals.append(f"0x{bgra:08X}u")
    lines = ["// Generated by tools/gen_icon.py -- 32x32 BGRA pixels for Sarab tray icon.", "static const uint32_t SARAB_ICON_32[1024] = {"]
    for i in range(0, len(bgra_vals), 8):
        lines.append("    " + ", ".join(bgra_vals[i : i + 8]) + ",")
    lines.append("};")
    (assets / "sarab_icon_rgba.h").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"Generated assets/sarab.ico ({os.path.getsize(assets / 'sarab.ico')} bytes) and preview.")


if __name__ == "__main__":
    main()
