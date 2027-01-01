"""Map measurements and explicitly heuristic architectural proxies."""

import json
from collections import Counter, defaultdict
from math import atan2, degrees, dist
from statistics import mean, median

from shapely import LineString, get_parts, orient_polygons, polygonize, union_all

from .wad import require


def regions(m):
    # Assign planar faces by their directed edge owners, then remove
    # self-references. A sector may still have many disconnected components.
    edges, owners = [], {}
    for a, b, _, _, _, r, l in m["LINEDEFS"]:
        p, q = m["VERTEXES"][a], m["VERTEXES"][b]
        front = m["SIDEDEFS"][r][-1]
        back = m["SIDEDEFS"][l][-1] if l >= 0 else None
        if p != q and front != back:
            edges.append(LineString([p, q]))
            owners[p, q], owners[q, p] = front, back
    groups = defaultdict(list)
    for face in get_parts(polygonize(edges)):
        ring = list(orient_polygons(face, exterior_cw=True).exterior.coords)
        sector = Counter(owners.get(e) for e in zip(ring, ring[1:])).most_common(1)[0][0]
        if sector is not None:
            groups[sector].append(face)
    return {i: list(get_parts(union_all(faces))) for i, faces in groups.items()}


def summary(values):
    values = list(values)
    if not values:
        return {}
    return dict(
        min=min(values),
        max=max(values),
        mean=round(mean(values), 2),
        median=median(values),
        hist=dict(sorted(Counter(values).items())),
    )


def ranked(c):
    return {k: round(v, 2) for k, v in c.most_common() if v > 0}


def profile(key, m, indices=None, parts=None):
    if parts is None:
        parts = regions(m)
    sectors = m["SECTORS"]
    ids = sorted(indices if indices is not None else range(len(sectors)))
    chosen = set(ids)
    counts = defaultdict(Counter)
    angles, lengths, steps, contrast = [], [], [], []
    widths, spans, areas = [], [], []
    neighbors = defaultdict(set)
    shapes = Counter()
    for i in ids:
        f, c, flat, lid, light, effect, _ = sectors[i]
        area = sum(p.area for p in parts.get(i, []))
        areas.append(area)
        for k, v in [
            ("floor", flat),
            ("ceiling", lid),
            ("pairs", flat + "/" + lid),
            ("floor_light", f"{flat}/{light}"),
            ("light_area", str(light)),
        ]:
            counts[k][v] += area
        if effect in (4, 5, 7, 11, 16):
            counts["damage"][flat] += area
        if effect in (1, 2, 3, 4, 8, 12, 13, 17):
            counts["lighting_effects"][str(effect)] += 1
        for poly in parts.get(i, []):
            shapes["convex" if poly.equals(poly.convex_hull) else "concave"] += 1
            rect = list(poly.minimum_rotated_rectangle.exterior.coords)
            w, h = sorted(round(dist(a, b)) for a, b in zip(rect[:2], rect[1:3]))
            if h >= w * 2.5:
                widths.append(w)
            if w >= 96 and c - f >= 56:
                spans.append(h)
            shapes["small_closed_components"] += int(c <= f and h <= 192)
            shapes["interior_rings"] += len(poly.interiors)
    for a, b, _, _, _, r, l in m["LINEDEFS"]:
        p, q = m["VERTEXES"][a], m["VERTEXES"][b]
        length = dist(p, q)
        sides = m["SIDEDEFS"]
        if not any(s >= 0 and sides[s][-1] in chosen for s in (r, l)):
            continue
        lengths.append(round(length))
        angles.append(round(degrees(atan2(q[1] - p[1], q[0] - p[0])) % 180, 1))
        if l >= 0:
            i, j = sides[r][-1], sides[l][-1]
            if i != j:
                neighbors[i].add(j)
                neighbors[j].add(i)
                u, v = sectors[i], sectors[j]
                steps.append(abs(u[0] - v[0]))
                contrast.append(abs(u[4] - v[4]))
                counts["floor_neighbors"]["/".join(sorted([u[2], v[2]]))] += length
        for s, t in [(r, l), (l, r)]:
            if s < 0 or sides[s][-1] not in chosen:
                continue
            _, _, upper, lower, mid, i = sides[s]
            f, c, flat, lid, light, *_ = sectors[i]
            heights = [0, 0, c - f]
            if t >= 0:
                low, high, _, sky, *_ = sectors[sides[t][-1]]
                heights = [
                    0 if lid == sky == "F_SKY1" else c - max(f, high),
                    min(c, low) - f,
                    min(c, high) - max(f, low),
                ]
            for slot, tex, height in zip(
                ("upper", "lower", "middle"), (upper, lower, mid), heights
            ):
                if tex == "-" or height <= 0:
                    continue
                area = height * length
                counts[slot][tex] += area
                counts["wall"][tex] += area
                counts["wall_light"][f"{tex}/{light}"] += area
                counts["wall_floor"][tex + "/" + flat] += area
                context = "exterior" if lid == "F_SKY1" else "interior"
                counts[context][tex] += area
    for i in ids:
        delta = [sectors[j][0] - sectors[i][0] for j in neighbors[i]]
        if delta:
            shapes["raised"] += int(max(delta) < 0)
            shapes["recessed"] += int(min(delta) > 0)
            shapes["stair_candidates"] += int(any(0 < x <= 24 and -x in delta for x in delta))
    for category, prefixes in dict(
        switch=("SW1", "SW2"),
        door=("DOOR", "BIGDOOR", "EXITDOOR"),
        trim=("SUPPORT", "METAL", "DOORTRAK", "LITE", "LIGHT", "STEP"),
        animated=("BLODGR", "SLADRIP", "FIRE", "NUKAGE", "FWATER", "SWATER", "LAVA", "BLOOD"),
        hazard=("NUKAGE", "LAVA", "BLOOD", "SLIME"),
    ).items():
        for k in ("wall", "floor", "ceiling"):
            counts[category].update({t: a for t, a in counts[k].items() if t.startswith(prefixes)})
    counts["accent"].update(
        {t: a for t, a in counts["wall"].items() if a < sum(counts["wall"].values()) * 0.03}
    )
    fields = dict(
        floor_z=[sectors[i][0] for i in ids],
        ceiling_z=[sectors[i][1] for i in ids],
        light=[sectors[i][4] for i in ids],
        clearance=[sectors[i][1] - sectors[i][0] for i in ids],
        contrast=contrast,
        step=steps,
        area=areas,
        length=lengths,
        angle=angles,
    )
    return dict(
        id=key,
        sectors=len(ids),
        components=sum(len(parts.get(i, [])) for i in ids),
        unpolygonized=[i for i in ids if i not in parts],
        sky_fraction=round(counts["ceiling"]["F_SKY1"] / max(sum(areas), 1), 4),
        orthogonal=round(sum(a in (0, 90) for a in angles) / max(len(angles), 1), 4),
        measured={k: summary(v) for k, v in fields.items()},
        materials={k: ranked(v) for k, v in counts.items()},
        inferred=dict(
            features=dict(shapes),
            room_span=summary(spans),
            corridor_width=summary(widths),
            step_rises=summary(x for x in steps if 0 < x <= 24),
        ),
    )


def analyze(wad, dest):
    require(wad.maps, "no complete episode maps")
    dest.mkdir(exist_ok=True, parents=True)
    profiles = {}
    for key in sorted(wad.maps):
        result = profile(key, wad.read_map(key))
        profiles[key] = result
        (dest / f"{key}.json").write_text(json.dumps(result, indent=2) + "\n")
    return profiles
