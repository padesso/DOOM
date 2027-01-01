"""Spatial plan and roles. The WAD compiler owns all binary indices."""

import re
from dataclasses import asdict
from itertools import groupby
from random import Random

import shapely as sh
from shapely.affinity import translate

from .geometry import PLAYER_CLEARANCE, ring, subdivide
from .wad import ROOT, require

TITLES = dict(
    re.findall(
        r'HUSTR_(E\dM\d)\s+"E\dM\d: ([^"]+)"', (ROOT / "linuxdoom-1.10/d_englsh.h").read_text()
    )
)


def layout(keys, rng, pitch):
    coords = {}
    # Start at the hub of the first district. Snake the districts clockwise.
    for d, (_, names) in enumerate(groupby(sorted(keys), key=lambda k: k[1])):
        names = list(names)
        dx, dy = [(0, 3), (3, 3), (3, 0), (0, 0)][d] if d < 4 else (3 * (d - 2), 0)
        cells = [(1, 1), (1, 2), (2, 2), (2, 1), (2, 0), (1, 0), (0, 0), (0, 1), (0, 2)]
        if len(names) < 9:
            # Grow from the inner corner so even a singleton touches its
            # neighboring districts. Every prefix forms a connected patch.
            cells = [(0, 0), (1, 0), (1, 1), (0, 1), (0, 2), (1, 2), (2, 2), (2, 1)]
            cells = [(2 - x if dx == 0 else x, 2 - y if dy == 0 else y) for x, y in cells]
        for k, (x, y) in zip(names, cells):
            coords[k] = (x + dx, y + dy)
    # Join neighboring sites first, then retain selected cycle edges.
    candidates = sorted(
        (abs(x - u) + abs(y - v), rng.random(), a, b)
        for a, (x, y) in coords.items()
        for b, (u, v) in coords.items()
        if a < b
    )
    groups = {k: {k} for k in coords}
    links = []
    for distance, _, a, b in candidates:
        if groups[a] != groups[b]:
            require(distance == 1, "noncontiguous episode layout")
            joined = groups[a] | groups[b]
            for k in joined:
                groups[k] = joined
        elif distance != 1 or rng.random() > (0.66 if a[1] == b[1] else 0.18):
            continue
        links.append((a, b))
    x, y = zip(*coords.values())
    return {
        k: ((2 * i - max(x) - min(x)) * pitch // 2, (2 * j - max(y) - min(y)) * pitch // 2)
        for k, (i, j) in coords.items()
    }, links


def palette(p, walls, used):
    m = p["materials"]
    pool = [
        t
        for t in m["wall"]
        if walls.get(t, (0, 0))[1] == 128
        and not t.startswith(("SW", "MID", "SKY", "DOOR", "BIGDOOR", "LITE", "EXIT"))
    ]
    require(pool, f"no full-height palette for {p['id']}")
    floor = next(iter(m["floor"]))
    ceiling = next(iter(m["ceiling"]))
    if p["sky_fraction"] > 0.38:
        ceiling = "F_SKY1"
    wall = next((t for t in pool[:5] if (t, floor, ceiling) not in used), pool[0])
    used.add((wall, floor, ceiling))
    second = next((t for t in pool if t != wall), "METAL1")
    trim = next((t for t in m["trim"] if walls[t][1] == 128), "SUPPORT3")
    liquid = next(
        (t for t in m["floor"] if t.startswith(("LAVA", "BLOOD", "FWATER", "NUKAGE"))), None
    )
    alt = next((t for t in m["floor"] if t != floor), floor)
    return dict(
        wall=wall, accent=second, trim=trim, floor=floor, ceiling=ceiling, alt=alt, liquid=liquid
    )


def add(world, room, poly, role, state, wall):
    cells = world["cells"]
    cells.append(
        dict(
            id=f"{room}.{len(cells):04}",
            room=room,
            vertices=ring(poly)[:-1],
            role=role,
            state=state,
            wall=wall,
            neighbors=[],
        )
    )


def chamber(world, k, p, center, cfg, walls, used):
    rng = Random(f"{cfg.seed}-{k}")
    stats = p["measured"]
    pal = palette(p, walls, used)
    span = p["inferred"]["room_span"].get("median", 256)

    def half():
        size = round((span * 0.5 + rng.randint(688, 1104)) / 32) * 32
        return min(cfg.maximum, max(cfg.minimum, size)) // 2

    w, h = half(), half()
    z = max(-8, min(8, round(stats["floor_z"]["median"] / 8) * 8))
    height = min(208, max(96, round(stats["clearance"]["median"] / 8) * 8))
    light = max(112, min(224, round(stats["light"]["median"])))
    contrast = max(16, min(48, round(stats["contrast"].get("mean", 16) / 16) * 16))
    rise = max(4, min(12, round(p["inferred"]["step_rises"].get("median", 8))))
    bounds = sh.box(-w, -h, w, h)
    polys, sites = subdivide(bounds, rng, cfg, p["orthogonal"])
    cx, cy = center
    world["rooms"][k] = dict(
        center=center,
        half=[w, h],
        name=TITLES.get(k, k),
        episode=int(k[1]),
        palette=pal,
        z=z,
        light=light,
        seeds=[(cx + x, cy + y) for x, y in sites],
    )
    # Protect a full-width axial cross. Compose opposing bays as piers,
    # a basin and a stepped dais around the central court.
    r = cfg.passage // 2
    axes = sh.union(sh.box(-r, -h, r, h), sh.box(-w, -r, w, r))
    phase = rng.randrange(4)
    candidates = {}
    for i, poly in enumerate(polys):
        x, y = poly.centroid.coords[0]
        q = (
            [(1, 1), (-1, 1), (-1, -1), (1, -1)].index((1 if x > 0 else -1, 1 if y > 0 else -1))
            + phase
        ) % 4
        if poly.intersection(axes).area == 0:
            candidates.setdefault(q, []).append(
                (abs(abs(x) / w - 0.52) + abs(abs(y) / h - 0.52), i)
            )
    piers = {
        min(group)[1]
        for q, group in candidates.items()
        if q == 0
        or (
            q == 2
            and (p["orthogonal"] > 0.75 or p["inferred"]["features"].get("interior_rings", 0) > 20)
        )
    }
    roles = {}
    for q, group in candidates.items():
        for rank, (_, i) in enumerate(sorted(group)):
            if i in piers:
                roles[i] = "column"
            elif q == 1:
                roles[i] = "liquid" if pal["liquid"] else "recess"
            elif q == 3:
                roles[i] = "platform" if rank % 3 else "stair"
            elif rank == 1 and p["orthogonal"] < 0.7:
                roles[i] = "column"
            else:
                roles[i] = "low" if rank % 2 else "trim"
    # Close pockets behind piers that cannot admit a player, keeping the
    # atomic sector for later experiments. Repeat if another pocket appears.
    while True:
        open_indices = [i for i in range(len(polys)) if roles.get(i) != "column"]
        safe = sh.union_all([polys[i] for i in open_indices]).buffer(-PLAYER_CLEARANCE)
        hub = next(part for part in sh.get_parts(safe) if part.contains(sh.Point(0, 0)))
        trapped = [i for i in open_indices if not hub.intersects(polys[i])]
        if not trapped:
            break
        for i in trapped:
            roles[i] = "column"
    for i, poly in enumerate(polys):
        role = roles.get(i, "high" if poly.distance(sh.Point(0, 0)) < 96 else "open")
        if cfg.mode == "hybrid" and i < len(sites):
            role = "high" if poly.covers(sh.Point(0, 0)) else "stair"
        floor, ceil, flat, lid, l = z, z + height, pal["floor"], pal["ceiling"], light
        wall = pal["wall"]
        if role == "column":
            ceil, lid, wall = floor, "CEIL5_1", pal["accent"]
        elif role in ("liquid", "recess"):
            floor -= rise
            flat = pal["liquid"] or pal["alt"]
            l -= contrast
        elif role in ("stair", "platform"):
            floor += rise if role == "platform" else rise // 2
            flat = pal["alt"]
            l += contrast
        elif role == "high":
            ceil += 32
            l += contrast
        elif role in ("low", "trim"):
            ceil -= 24
            l -= contrast
            wall = pal["trim"] if role == "trim" else pal["accent"]
        add(
            world,
            k,
            translate(poly, cx, cy),
            role,
            [floor, ceil, flat, lid, min(l, 255), 0, 0],
            wall,
        )


def passage(world, a, b, cfg, rng):
    rooms = world["rooms"]
    vertical = rooms[a]["center"][0] == rooms[b]["center"][0]
    axis = int(vertical)
    if rooms[a]["center"][axis] > rooms[b]["center"][axis]:
        a, b = b, a
    first, last = rooms[a], rooms[b]

    def xy(t, s):
        u = first["center"][1 - axis] + s
        return (u, t) if vertical else (t, u)

    start = first["center"][axis] + first["half"][axis]
    end = last["center"][axis] - last["half"][axis]
    r = cfg.passage // 2
    shift = (2 * r + 48) * rng.choice([-1, 1])
    lo, hi = sorted([0, shift])
    # Two turns in each direction interrupt views through successive rooms.
    mid = (start + end) // 2
    left, right = mid - 2 * r - 32, mid + 2 * r + 32
    spans = [
        (start, -r, left - r, r),
        (left - r, lo - r, left + r, hi + r),
        (left + r, shift - r, right - r, shift + r),
        (right - r, lo - r, right + r, hi + r),
        (right + r, -r, end, r),
    ]
    for i, (t, s, T, S) in enumerate(spans):
        room = first if i < 2 else last
        pal = room["palette"]
        z = 0 if i == 2 else room["z"]
        state = [
            z,
            80 if i == 2 else 96,
            pal["floor"],
            "CEIL5_1",
            room["light"] - 16 if i % 2 else 176,
            0,
            0,
        ]
        add(
            world,
            f"{a}-{b}",
            sh.box(*xy(t, s), *xy(T, S)),
            "doorway" if i == 2 else "passage",
            state,
            pal["trim"] if i % 2 == 0 else pal["accent"],
        )
    world["routes"].append(
        dict(
            rooms=[a, b],
            path=[
                first["center"],
                xy(left, 0),
                xy(left, shift),
                xy(right, shift),
                xy(right, 0),
                last["center"],
            ],
        )
    )


def plan(profiles, walls, cfg):
    rng = Random(cfg.seed)
    coords, links = layout(profiles, rng, cfg.maximum + max(640, 4 * cfg.passage + 128))
    world = dict(
        format="doomlab-001",
        config=asdict(cfg),
        rooms={},
        cells=[],
        routes=[],
        start=next(iter(coords)),
    )
    used = set()
    for k, center in coords.items():
        chamber(world, k, profiles[k], center, cfg, walls, used)
    for a, b in links:
        passage(world, a, b, cfg, rng)
    key = max(coords, key=lambda k: coords[k][::-1])
    room = world["rooms"][key]
    x, y = coords[key]
    y += room["half"][1]
    add(
        world,
        "exit",
        sh.box(x - 64, y, x + 64, y + 128),
        "exit",
        [room["z"], room["z"] + 72, room["palette"]["floor"], "CEIL5_1", 224, 0, 0],
        "EXITSTON",
    )
    world["exit"] = dict(room=key, wall=[(x - 16, y + 128), (x + 16, y + 128)], use=[x, y + 96])
    return world
