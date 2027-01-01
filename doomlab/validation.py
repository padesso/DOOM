"""Checks for maps emitted by this experiment, not a general WAD safety checker."""

import struct

import shapely as sh

from .geometry import PLAYER_CLEARANCE
from .wad import ORDER, Wad, require

HEIGHT, STEP = 56, 24


def limits(m):
    for k in ORDER[:-2]:
        require(0 < len(m[k]) < 32768, f"{k} outside signed short budget")
    require(all(abs(n) < 16384 for v in m["VERTEXES"] for n in v), "fixed point span")
    require(
        len(m["REJECT"]) == (len(m["SECTORS"]) ** 2 + 7) // 8 and not any(m["REJECT"]), "REJECT"
    )
    data = m["BLOCKMAP"]
    require(8 < len(data) <= 65534 and len(data) % 2 == 0, "BLOCKMAP signed word budget")
    words = struct.unpack(f"<{len(data) // 2}h", data)
    x, y, w, h = words[:4]
    end = 4 + w * h
    require(w > 0 and h > 0 and end < len(words), "BLOCKMAP size")
    require(
        all(x <= u < x + 128 * w and y <= v < y + 128 * h for u, v in m["VERTEXES"]),
        "BLOCKMAP extent",
    )
    seen = set()
    for p in set(words[4:end]):
        require(end <= p < len(words) and words[p] == 0, "BLOCKMAP offset")
        p += 1
        while p < len(words) and words[p] != -1:
            require(0 <= words[p] < len(m["LINEDEFS"]), "BLOCKMAP line")
            seen.add(words[p])
            p += 1
        require(p < len(words), "BLOCKMAP terminator")
    require(len(seen) == len(m["LINEDEFS"]), "missing BLOCKMAP lines")


def bsp(m):
    v, s, l = m["VERTEXES"], m["SIDEDEFS"], m["LINEDEFS"]
    require(len(set(v)) == len(v), "duplicate vertices")
    owner = []
    for a, b, _, i, d, offset in m["SEGS"]:
        require(
            0 <= a < len(v)
            and 0 <= b < len(v)
            and a != b
            and 0 <= i < len(l)
            and d in (0, 1)
            and l[i][5 + d] >= 0
            and offset >= 0,
            "invalid seg",
        )
        owner.append(s[l[i][5 + d]][-1])
    index = 0
    for count, start in m["SSECTORS"]:
        require(
            count > 0
            and start == index
            and start + count <= len(owner)
            and len(set(owner[start : start + count])) == 1,
            "invalid subsector",
        )
        index += count
    require(index == len(owner), "orphan seg")
    children = []
    for i, node in enumerate(m["NODES"]):
        require(node[2:4] != (0, 0), "zero partition")
        for child in node[-2:]:
            require(
                child < i or 32768 <= child < 32768 + len(m["SSECTORS"]), "invalid BSP reference"
            )
            children.append(child)
    expected = [*range(len(m["NODES"]) - 1), *range(32768, 32768 + len(m["SSECTORS"]))]
    require(sorted(children) == expected, "BSP is not a tree")


def reconcile(world, m, resources, update):
    """Match oriented endpoints first. Derive sector permutation from final sides."""
    walls, flats = resources
    sectors = m["SECTORS"]
    for f, c, flat, lid, light, special, _ in sectors:
        require(
            flat in flats and lid in flats and f <= c and 0 <= light <= 255 and not special,
            "sector",
        )
    for _, _, u, d, mid, i in m["SIDEDEFS"]:
        require(
            u in walls and d in walls and (mid == "-" or mid in walls) and 0 <= i < len(sectors),
            "sidedef material or sector",
        )
    actual = {}
    for idx, (a, b, flags, special, tag, front, back) in enumerate(m["LINEDEFS"]):
        require(
            0 <= a < len(m["VERTEXES"]) and 0 <= b < len(m["VERTEXES"]) and a != b, "line vertex"
        )
        edge = m["VERTEXES"][a], m["VERTEXES"][b]
        require(edge not in actual and edge[::-1] not in actual, "duplicate line")
        actual[edge] = idx
    cells = {c["id"]: c for c in world["cells"]}
    permutation = {}
    for e in world["boundaries"]:
        front, back = e["front"], e["back"]
        if e["line"] is None:
            require(back and cells[front]["sector"] == cells[back]["sector"], "omitted line")
            continue
        points = tuple(map(tuple, e["points"]))
        idx = actual.pop(points, None)
        require(idx is not None and (update or e["line"] == idx), "line orientation or index")
        e["line"] = idx
        _, _, flags, special, tag, r, l = m["LINEDEFS"][idx]
        switch = points == tuple(map(tuple, world["exit"]["wall"]))
        require(
            flags == (4 if back else 1)
            and special == (11 if switch else 0)
            and tag == 0
            and (back or l == -1),
            "line flags or action",
        )
        for key, other, side in [(front, back, r), (back, front, l)]:
            if key is None:
                continue
            require(0 <= side < len(m["SIDEDEFS"]), "line sidedef")
            c = cells[key]
            _, _, u, d, mid, i = m["SIDEDEFS"][side]
            wall = cells[other]["wall"] if other and cells[other]["role"] == "column" else c["wall"]
            require(
                u == d == wall and mid == ("SW1EXIT" if switch else "-" if other else wall), "wall"
            )
            require(
                tuple(c["state"]) == sectors[i] and permutation.setdefault(c["sector"], i) == i,
                "cell sector mismatch",
            )
    require(
        not actual and len(set(permutation.values())) == len(permutation) == len(sectors),
        "sector mapping",
    )
    for c in cells.values():
        require(c["sector"] in permutation, "unmapped sector")
        i = permutation[c["sector"]]
        require(tuple(c["state"]) == sectors[i], "merged cell state mismatch")
        require(update or c["sector"] == i, "sector index changed")
        c["sector"] = i
    require(m["THINGS"] == [(*world["rooms"][world["start"]]["center"], 90, 1, 7)], "player start")


def navigation(world):
    cells = {c["id"]: c for c in world["cells"]}
    shapes = {k: sh.Polygon(c["vertices"]) for k, c in cells.items()}
    cfg = world["config"]
    for key, p in shapes.items():
        require(
            p.is_valid
            and not p.exterior.is_ccw
            and p.area >= cfg["min_area"]
            and p.minimum_clearance >= cfg["min_wall"],
            "cell geometry " + key,
        )
    all_polys = list(shapes.values())
    surface = sh.union_all(all_polys)
    require(
        surface.geom_type == "Polygon" and surface.area == sum(sh.area(all_polys)), "overlap or gap"
    )
    for name, room in world["rooms"].items():
        x, y = room["center"]
        w, h = room["half"]
        area = sh.union_all([shapes[k] for k, c in cells.items() if c["room"] == name])
        require(area.equals(sh.box(x - w, y - h, x + w, y + h)), "chamber coverage " + name)
    for edge in world["boundaries"]:
        a, b = edge["front"], edge["back"]
        line = sh.LineString(edge["points"])
        require(
            line.length >= cfg["min_wall"] and shapes[a].boundary.covers(line), "invalid boundary"
        )
        if not b:
            require(surface.boundary.covers(line), "interior crack")
            continue
        require(shapes[b].boundary.covers(line), "unmatched boundary")
        f, c = cells[a]["state"][:2]
        g, d = cells[b]["state"][:2]
        clear = min(c, d) - max(f, g) >= HEIGHT
        edge["step_allowed"] = [clear and g - f <= STEP, clear and f - g <= STEP]
        if min(c - f, d - g) >= HEIGHT:
            require(all(edge["step_allowed"]), "one-way step or low portal")
    opened = [k for k, c in cells.items() if c["state"][1] - c["state"][0] >= HEIGHT]
    # A circumscribed disk conservatively covers Doom's square collision box,
    # including oblique corner contact. Recheck the real moves in tests/probe.c.
    floor = sh.union_all([shapes[k] for k in opened])
    safe = floor.buffer(-PLAYER_CLEARANCE)
    start = sh.Point(world["rooms"][world["start"]]["center"])
    connected = next((p for p in sh.get_parts(safe) if p.contains(start)), None)
    require(connected is not None, "blocked start")
    for k, c in cells.items():
        c["traversable"] = connected.intersects(shapes[k])
    for name, room in world["rooms"].items():
        require(connected.contains(sh.Point(room["center"])), "unreachable " + name)
    end = world["exit"]
    require(
        connected.covers(sh.LineString([world["rooms"][end["room"]]["center"], end["use"]])),
        "exit unreachable",
    )
    require(all(cells[k]["traversable"] for k in opened), "isolated open cell")
    for route in world["routes"]:
        path = sh.LineString(route["path"])
        require(
            connected.covers(path) and floor.boundary.distance(path) >= cfg["passage"] / 2 - 0.01,
            "narrow passage " + str(route["rooms"]),
        )
    return dict(
        reachable=len(world["rooms"]),
        routes=len(world["routes"]),
        isolated=[k for k in opened if not cells[k]["traversable"]],
    )


def validate(path, world, resources, update=False):
    wad = Wad(path, b"PWAD")
    require(wad.names == ["E1M1", *ORDER], "unexpected resource lumps")
    m = wad.read_map("E1M1")
    limits(m)
    reconcile(world, m, resources, update)
    bsp(m)
    return dict(counts={k: len(v) for k, v in m.items()}, navigation=navigation(world))
