"""Compile clockwise cell boundaries to right-hand sidedefs and classic BSP."""

import subprocess
from collections import defaultdict
from itertools import pairwise
from math import dist
from pathlib import Path
from tempfile import TemporaryDirectory

from .blockmap import coverage
from .wad import ROOT, Wad, raw_map, require


def boundaries(world):
    points = [tuple(v) for c in world["cells"] for v in c["vertices"]]
    points.extend(map(tuple, world["exit"]["wall"]))
    runs = defaultdict(set)
    for x, y in points:
        runs[0, x].add(y)
        runs[1, y].add(x)
    edges = defaultdict(list)
    for i, c in enumerate(world["cells"]):
        coords = list(map(tuple, c["vertices"]))
        for a, b in pairwise(coords + coords[:1]):
            chain = [a, b]
            # Only the axial interfaces between generated patches can
            # contain a T. Interior Voronoi edges share both endpoints.
            for axis in (0, 1):
                if a[axis] == b[axis]:
                    lo, hi = sorted([a[1 - axis], b[1 - axis]])
                    split = [
                        (a[0], t) if axis == 0 else (t, a[1])
                        for t in runs[axis, a[axis]]
                        if lo < t < hi
                    ]
                    chain = sorted([a, b, *split], reverse=a > b)
            for p, q in pairwise(chain):
                require(dist(p, q) >= world["config"]["min_wall"], f"short edge {p} {q}")
                edges[tuple(sorted((p, q)))].append((i, p, q))
    for group in edges.values():
        i, a, b = group[0]
        require(len(group) == 1 or (len(group) == 2 and group[1][1:] == (b, a)), "bad edge winding")
        yield i, group[1][0] if len(group) == 2 else None, a, b


def compile_map(world):
    cells = world["cells"]
    vertices, lines, sides, sectors = {}, [], [], []
    edges = list(boundaries(world))
    groups = list(range(len(cells)))

    def root(i):
        while i != groups[i]:
            i = groups[i]
        return i

    if world["config"]["policy"] == "static":
        for i, j, _, _ in edges:
            if (
                j is not None
                and cells[i]["room"] == cells[j]["room"]
                and cells[i]["state"] == cells[j]["state"]
            ):
                groups[root(j)] = root(i)
    ids = {}
    for i, c in enumerate(cells):
        c["sector"] = ids.setdefault(root(i), len(ids))
        if c["sector"] == len(sectors):
            sectors.append(c["state"])
        c["neighbors"] = []
    world["boundaries"] = []

    def side(i, j, exit_switch):
        c = cells[i]
        wall = c["wall"]
        if j is not None and cells[j]["role"] == "column":
            wall = cells[j]["wall"]
        mid = "SW1EXIT" if exit_switch else (wall if j is None else "-")
        sides.append((0, 0, wall, wall, mid, c["sector"]))
        return len(sides) - 1

    for i, j, a, b in edges:
        single = j is None
        if not single:
            cells[i]["neighbors"].append(cells[j]["id"])
            cells[j]["neighbors"].append(cells[i]["id"])
        edge = dict(
            points=[a, b],
            front=cells[i]["id"],
            back=None if single else cells[j]["id"],
            constraint="fixed" if single else "shared",
            line=None,
        )
        world["boundaries"].append(edge)
        if not single and cells[i]["sector"] == cells[j]["sector"]:
            continue
        switch = [a, b] == list(map(tuple, world["exit"]["wall"]))
        edge["line"] = len(lines)
        lines.append(
            (
                vertices.setdefault(a, len(vertices)),
                vertices.setdefault(b, len(vertices)),
                1 if single else 4,
                11 if switch else 0,
                0,
                side(i, j, switch),
                -1 if single else side(j, i, False),
            )
        )
    require(sum(line[3] == 11 for line in lines) == int(bool(world["exit"]["wall"])), "exit panel count")
    x, y = world["rooms"][world["start"]]["center"]
    return raw_map(
        dict(
            THINGS=[(x, y, 90, 1, 7)],
            VERTEXES=vertices,
            LINEDEFS=lines,
            SIDEDEFS=sides,
            SECTORS=sectors,
        )
    )


def build(world, output):
    builder = ROOT / ".doomlab/build/zdbsp"
    require(builder.is_file(), "run ./setup-lab.sh first")
    with TemporaryDirectory() as folder:
        raw = Path(folder) / "input.wad"
        raw.write_bytes(compile_map(world))
        target = Path(folder) / "nodes.wad"
        # Split cost changes BSP partition choice without moving map geometry.
        # Retry only the specific classic-precision collapse case.
        for cost in (8, 40, 24, 4, 16):
            result = subprocess.run(
                [builder, "-R", "-q", f"-s{cost}", "-o", target, raw],
                capture_output=True,
                timeout=60,
                check=False,
            )
            require(result.returncode == 0, f"ZDBSP failed: {result.stderr[-300:]!r}")
            m = Wad(target, b"PWAD").read_map("E1M1")
            try:
                compact_splits(m)
            except CollapsedLeaf:
                continue
            world["split_cost"] = cost
            break
        else:
            raise ValueError("all BSP candidates contained collapsed leaves")
        world["blockmap_additions"] = coverage(m, complete=True)
        Path(output).write_bytes(raw_map(m))


class CollapsedLeaf(ValueError):
    pass


def compact_splits(m):
    """Coalesce BSP-only vertices that coincide at classic integer precision."""
    points = {}
    remap = [points.setdefault(v, len(points)) for v in m["VERTEXES"]]
    if len(points) == len(remap):
        return False
    m["VERTEXES"] = list(points)
    m["LINEDEFS"] = [(remap[a], remap[b], *rest) for a, b, *rest in m["LINEDEFS"]]
    segs, subsectors = [], []
    for count, start in m["SSECTORS"]:
        first = len(segs)
        for a, b, *rest in m["SEGS"][start : start + count]:
            if remap[a] != remap[b]:
                segs.append((remap[a], remap[b], *rest))
        if len(segs) == first:
            raise CollapsedLeaf("collapsed BSP leaf")
        subsectors.append((len(segs) - first, first))
    m["SEGS"], m["SSECTORS"] = segs, subsectors
    return True
