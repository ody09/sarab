"""Generate deterministic LUT and gradient tables in core/src/tables.blood."""

import math
from pathlib import Path


def lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def smooth(t: float) -> float:
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def gradient(stops, n: int) -> list[int]:
    out = []
    for i in range(n):
        u = i / (n - 1) if n > 1 else 0.0
        r = g = b = 0.0
        for j in range(len(stops) - 1):
            u0, c0 = stops[j]
            u1, c1 = stops[j + 1]
            if u <= u1 or j == len(stops) - 2:
                t = (u - u0) / (u1 - u0) if u1 > u0 else 0.0
                t = max(0.0, min(1.0, t))
                r = lerp(c0[0], c1[0], t)
                g = lerp(c0[1], c1[1], t)
                b = lerp(c0[2], c1[2], t)
                break
        R = int(round(max(0.0, min(255.0, r))))
        G = int(round(max(0.0, min(255.0, g))))
        B = int(round(max(0.0, min(255.0, b))))
        out.append((R << 16) | (G << 8) | B)
    return out


def main() -> None:
    tables = []

    raw = []
    for i in range(256):
        u = i / 255.0
        a = min(1.0, u / 0.06)
        rise = smooth(a)
        fall = (1.0 - u) ** 1.35
        raw.append(rise * fall)
    mx = max(raw)
    prof = [int(round(v / mx * 32767)) for v in raw]
    tables.append(("AURORA_PROF", "i32", prof))

    emerald = [
        (0.00, (0, 0, 0)),
        (0.06, (4, 70, 40)),
        (0.14, (16, 196, 112)),
        (0.32, (14, 214, 148)),
        (0.55, (24, 170, 180)),
        (0.78, (86, 126, 224)),
        (1.00, (186, 170, 250)),
    ]
    teal = [
        (0.00, (0, 0, 0)),
        (0.06, (4, 40, 80)),
        (0.14, (8, 150, 214)),
        (0.34, (10, 128, 214)),
        (0.56, (40, 100, 206)),
        (0.80, (110, 110, 232)),
        (1.00, (188, 180, 248)),
    ]
    violet = [
        (0.00, (0, 0, 0)),
        (0.06, (20, 8, 44)),
        (0.14, (116, 44, 206)),
        (0.34, (116, 48, 200)),
        (0.58, (84, 48, 168)),
        (0.82, (140, 108, 226)),
        (1.00, (214, 196, 250)),
    ]
    tables.append(("AURORA_EMERALD", "u32", gradient(emerald, 128)))
    tables.append(("AURORA_TEAL", "u32", gradient(teal, 128)))
    tables.append(("AURORA_VIOLET", "u32", gradient(violet, 128)))

    asky = [
        (0.00, (2, 3, 14)),
        (0.30, (5, 9, 32)),
        (0.55, (8, 18, 48)),
        (0.74, (8, 27, 56)),
        (0.88, (5, 15, 32)),
        (1.00, (2, 5, 12)),
    ]
    tables.append(("AURORA_SKY", "u32", gradient(asky, 256)))

    l0 = [(0.0, (255, 176, 132)), (0.10, (240, 142, 116)), (0.45, (190, 98, 114)), (1.0, (118, 62, 100))]
    l1 = [(0.0, (236, 128, 110)), (0.10, (204, 100, 100)), (0.45, (146, 66, 90)), (1.0, (88, 42, 76))]
    l2 = [(0.0, (196, 92, 86)), (0.10, (150, 64, 80)), (0.45, (98, 40, 68)), (1.0, (50, 24, 54))]
    l3 = [(0.0, (88, 38, 54)), (0.12, (52, 24, 46)), (0.5, (24, 14, 32)), (1.0, (8, 6, 16))]
    for name, st in [("DUNE_SHADE0", l0), ("DUNE_SHADE1", l1), ("DUNE_SHADE2", l2), ("DUNE_SHADE3", l3)]:
        tables.append((name, "u32", gradient(st, 64)))

    disc = [(0.0, (255, 246, 214)), (0.55, (255, 226, 166)), (0.85, (255, 190, 112)), (1.0, (255, 158, 86))]
    tables.append(("SUN_DISC", "u32", gradient(disc, 32)))

    glow = []
    for i in range(64):
        u = i / 63.0
        g = 118.0 * ((1.0 - u) ** 3.0)
        glow.append((int(round(g)) << 16) | (int(round(g * 0.52)) << 8) | int(round(g * 0.26)))
    tables.append(("SUN_GLOW", "u32", glow))

    sky = [
        (0.00, (10, 12, 46)),
        (0.16, (30, 24, 78)),
        (0.32, (78, 40, 104)),
        (0.46, (146, 58, 108)),
        (0.58, (210, 88, 96)),
        (0.68, (246, 134, 84)),
        (0.76, (255, 186, 112)),
        (0.84, (255, 214, 146)),
        (0.92, (255, 226, 168)),
        (1.00, (246, 206, 152)),
    ]
    tables.append(("DUNE_SKY", "u32", gradient(sky, 512)))

    space = [(0.0, (4, 3, 14)), (0.45, (10, 7, 28)), (0.75, (8, 8, 26)), (1.0, (4, 4, 14))]
    tables.append(("SPACE_BG", "u32", gradient(space, 256)))

    nv = [
        (0.00, (0, 0, 0)),
        (0.18, (10, 4, 30)),
        (0.36, (42, 14, 84)),
        (0.54, (100, 28, 132)),
        (0.72, (172, 62, 152)),
        (0.88, (236, 130, 176)),
        (1.00, (255, 214, 224)),
    ]
    nt = [
        (0.00, (0, 0, 0)),
        (0.18, (2, 10, 30)),
        (0.36, (6, 40, 86)),
        (0.54, (10, 92, 146)),
        (0.72, (28, 156, 190)),
        (0.88, (96, 222, 224)),
        (1.00, (214, 252, 248)),
    ]
    tables.append(("NEBULA_VIOLET", "u32", gradient(nv, 256)))
    tables.append(("NEBULA_TEAL", "u32", gradient(nt, 256)))

    tables_done = False
    parts = ["namespace sarab\n"]
    for name, ty, vals in tables:
        lines = []
        per = 16
        for i in range(0, len(vals), per):
            chunk = vals[i : i + per]
            if ty == "u32":
                lines.append("    " + ", ".join(f"0x{v:06x}u32" for v in chunk) + ",")
            else:
                lines.append("    " + ", ".join(f"{v}i32" for v in chunk) + ",")
        prefix = (
            "/// Baked gradient and control tables (generated offline; tune the stops, not single entries).\n"
            if not tables_done
            else ""
        )
        parts.append(f"{prefix}pub const {name}: [{ty}; {len(vals)}] = [\n" + "\n".join(lines) + "\n]\n")
        tables_done = True

    full = (
        "namespace sarab\n\n"
        "/// Quarter-turn-indexed sine table: 1024 entries of Q15 sine (2^32 phase units per full turn).\n"
        "pub const SIN_LUT: [i32; 1024] = [\n"
    )
    sinvals = [round(32767 * math.sin(2 * math.pi * i / 1024)) for i in range(1024)]
    for i in range(0, 1024, 16):
        full += "    " + ", ".join(str(v) for v in sinvals[i : i + 16]) + ",\n"
    full += "]\n\n" + "\n".join(parts[1:])

    out_path = Path(__file__).resolve().parent.parent / "core" / "src" / "tables.blood"
    out_path.write_text(full, encoding="utf-8", newline="\n")
    print(f"wrote {out_path} ({len(full)} bytes)")


if __name__ == "__main__":
    main()
