"""Local-only vector atlases and a standalone report with relative image links."""

import hashlib
import json
import re
from html import escape
from pathlib import Path

from shapely import Polygon

from .analysis import profile, regions
from .wad import Wad

COLORS = ["#67daca", "#ffbb75", "#e9899a", "#b9a1ff"]
LAYERS = ["overview", "cells", "sectors", "floor", "ceiling", "light", "navigation"]


def svg(world, layer):
    coords = [v for c in world["cells"] for v in c["vertices"]]
    xs, ys = zip(*coords)
    x0, y0 = min(xs) - 260, -max(ys) - 260
    w, h = max(xs) - x0 + 260, -min(ys) - y0 + 260
    width = max(w, 3200)
    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{x0} {y0 - 400} {width} {h + 400}" width="{width}" height="{h + 400}" font-family="Arial" text-anchor="middle">',
        f'<rect x="{x0}" y="{y0 - 400}" width="{width}" height="{h + 400}" fill="#10151b"/>',
    ]

    def label(x, y, text, size, color="#edf2f4"):
        out.append(
            f'<text x="{x}" y="{-y}" fill="{color}" font-size="{size}" font-weight="600">{escape(str(text))}</text>'
        )

    legend = dict(
        overview="Episode colors  /  S start  /  X exit  /  north up",
        cells="Gold sites  /  black columns  /  white cell edges",
        sectors="Final sector IDs",
        floor="Floor elevation · map units",
        ceiling="Ceiling elevation · map units",
        light="Sector light · 0–255",
        navigation="Green walkable cells  /  gold tested paths  /  black obstacles",
    )
    cfg = world["config"]
    label(
        x0 + width / 2,
        -y0 + 120,
        f"{cfg['mode'].upper()}   /   {cfg['seed']}     +     {legend[layer]}",
        min(116, width // 52),
    )
    for c in world["cells"]:
        room = world["rooms"].get(c["room"])
        col = COLORS[(room["episode"] - 1) % 4] if room else "#728599"
        value = {
            "floor": c["state"][0],
            "ceiling": c["state"][1],
            "light": c["state"][4],
            "sectors": c["sector"],
        }.get(layer)
        if layer in ("floor", "ceiling", "light"):
            amount = (value + 24) * 5 if layer == "floor" else value
            col = f"hsl({210 - amount * 0.64:.1f},53%,{16 + amount * 0.19:.1f}%)"
        if layer == "navigation":
            col = "#20685e"
        solid = not c["traversable"]
        if solid:
            col = "#080b10"
        points = " ".join(f"{x},{-y}" for x, y in c["vertices"])
        stroke = "#c8d3dd" if layer == "cells" else "#10151b"
        opacity = 1 if solid else (0.36 if layer in ("overview", "sectors") else 0.85)
        out.append(
            f'<polygon points="{points}" fill="{col}" fill-opacity="{opacity}" stroke="{stroke}" stroke-width="3"/>'
        )
        if value is not None:
            p = Polygon(c["vertices"]).representative_point()
            label(round(p.x), round(p.y) - 9, value, 27)
    if layer == "navigation":
        for route in world["routes"]:
            pts = " ".join(f"{x},{-y}" for x, y in route["path"])
            out.append(f'<polyline fill="none" points="{pts}" stroke="#ffc972" stroke-width="24"/>')
    for k, r in world["rooms"].items():
        x, y = r["center"]
        a, b = r["half"]
        col = COLORS[(r["episode"] - 1) % 4]
        out.append(
            f'<rect x="{x - a}" y="{-y - b}" width="{2 * a}" height="{2 * b}" fill="none" stroke="{col}" stroke-width="13"/>'
        )
        if layer == "cells":
            for u, v in r["seeds"]:
                out.append(f'<circle cx="{u}" cy="{-v}" r="13" fill="#ffd066"/>')
        if layer in ("overview", "navigation"):
            suffix = "  S" if k == world["start"] else ""
            if k == world["exit"]["room"]:
                suffix += "  X"
            out.append(
                f'<rect x="{x - a + 15}" y="{-y - 151}" width="{2 * a - 30}" height="295" rx="25" fill="#10151b"/>'
            )
            label(x, y, k + suffix, 136, col)
            label(x, y - 96, r["name"], min(77, round(2.9 * a / len(r["name"]))))
    return "".join(out) + "</svg>"


def source_id(profiles):
    return hashlib.sha256(json.dumps(profiles, sort_keys=True).encode()).hexdigest()


def write_atlas(world, path, root, profiles):
    slug = path.stem
    if not re.fullmatch("[A-Za-z0-9_-]+", slug):
        raise ValueError("Use letters, digits, hyphen or underscore for WAD stem")
    folder = root / "previews" / slug
    folder.mkdir(parents=True, exist_ok=True)
    for layer in LAYERS:
        (folder / f"{layer}.svg").write_text(svg(world, layer))
    m = Wad(path, b"PWAD").read_map("E1M1")
    parts = regions(m)
    actual = {}
    for k in world["rooms"]:
        indices = {c["sector"] for c in world["cells"] if c["room"] == k}
        actual[k] = profile(k, m, indices, parts)
    results = dict(
        source=source_id(profiles),
        config=world["config"],
        rooms=world["rooms"],
        stats=world["stats"],
        start=world["start"],
        exit=world["exit"]["room"],
        actual=actual,
    )
    dest = root / "reports"
    dest.mkdir(exist_ok=True, parents=True)
    (dest / f"{slug}.json").write_text(json.dumps(results, indent=2))
    write_index(root, profiles)


def write_index(root, profiles):
    dest = root / "reports"
    dest.mkdir(exist_ok=True, parents=True)
    runs = {
        p.stem: json.loads(p.read_text())
        for p in sorted(dest.glob("*.json"))
        if re.fullmatch("[A-Za-z0-9_-]+", p.stem)
    }
    source = source_id(profiles)
    runs = {k: v for k, v in runs.items() if v.get("source") == source}
    data = json.dumps(dict(targets=profiles, runs=runs, layers=LAYERS)).replace("<", "\\u003c")

    template = Path(__file__).with_name("report.html").read_text()
    (dest / "index.html").write_text(template.replace("/*DATA*/", data))
