"""Bounded subdivisions. Reject the entire partition if snapping changes coverage."""

from dataclasses import dataclass
from itertools import pairwise
from math import ceil, dist, sqrt

import shapely as sh

from .wad import require

# P_CheckPosition tests a square. Enclose its corners in a conservative disk.
PLAYER_CLEARANCE = ceil(16 * sqrt(2))

MODES = ("voronoi", "mixed", "hybrid", "orthogonal")


@dataclass(frozen=True)
class Config:
    mode: str = "hybrid"
    seed: int = 1993
    policy: str = "mutable"
    distribution: str = "poisson"
    density: int = 21  # sites per 1024²
    relax: int = 1
    min_area: int = 2048
    min_wall: int = 8
    passage: int = 128
    minimum: int = 768
    maximum: int = 1408

    def __post_init__(self):
        require(self.mode in MODES and self.policy in ("static", "mutable"), "invalid mode/policy")
        require(self.distribution in ("poisson", "random"), "invalid point distribution")
        require(8 <= self.density <= 44 and 0 <= self.relax <= 8, "density 8..44, relaxation 0..8")
        require(
            768 <= self.minimum <= self.maximum <= 1536
            and self.minimum % 32 == self.maximum % 32 == 0,
            "dimensions must be multiples of 32, 768..1536",
        )
        require(
            64 <= self.passage <= 192 and self.passage % 16 == 0, "passage must be 64..192 by 16"
        )
        require(1 <= self.min_wall <= 32 and self.min_area > 0, "invalid geometry thresholds")


def ring(poly):
    return [tuple(map(int, p)) for p in sh.orient_polygons(poly, exterior_cw=True).exterior.coords]


def voronoi(bounds, count, rng, cfg):
    x, y, X, Y = bounds.bounds
    gap = 0.62 * sqrt(bounds.area / count) if cfg.distribution == "poisson" else 0
    sites = []
    for _ in range(200 * count):
        p = (rng.uniform(x, X), rng.uniform(y, Y))
        if all(dist(p, q) >= gap for q in sites):
            sites.append(p)
        if len(sites) == count:
            break
    require(len(sites) == count, "unable to sample requested density")
    for iteration in range(cfg.relax + 1):
        cells = sh.voronoi_polygons(sh.MultiPoint(sites), extend_to=bounds, ordered=True)
        polys = sh.intersection(sh.get_parts(cells), bounds)
        if iteration < cfg.relax:
            sites = [p.centroid.coords[0] for p in polys]
    return list(polys), sites


def tiles(bounds, rng, cfg, orthogonal):
    """A central court with four aisles and four independently composed bays."""
    x, y, X, Y = map(int, bounds.bounds)
    r = cfg.passage
    polys, sites = [], []
    if cfg.mode == "hybrid":
        center, sites = voronoi(sh.box(-r, -r, r, r), max(3, cfg.density // 5), rng, cfg)
        polys.extend(center)
    else:
        polys.append(sh.box(-r, -r, r, r))
    polys.extend(
        [sh.box(x, -r, -r, r), sh.box(r, -r, X, r), sh.box(-r, y, r, -r), sh.box(-r, r, r, Y)]
    )
    for i, (a, b) in enumerate([(X, Y), (x, y), (x, Y), (X, y)]):
        u, v = (r if a > 0 else -r), (r if b > 0 else -r)
        box = sh.box(u, v, a, b)
        if cfg.mode == "mixed" and i == 0:
            cells, sites = voronoi(box, max(3, cfg.density // 5), rng, cfg)
            polys.extend(cells)
            continue
        m = round(u + (a - u) * rng.uniform(0.38, 0.62))
        n = round(v + (b - v) * rng.uniform(0.38, 0.62))
        if cfg.mode == "orthogonal":
            polys.extend(
                sh.box(l, t, h, k) for l, h in [(u, m), (m, a)] for t, k in [(v, n), (n, b)]
            )
        elif cfg.mode == "mixed" and i == 2:
            # Angled transverse cut makes two trapezoids.
            far = round(u + (a - u) * (0.7 + 0.15 * (1 - orthogonal)))
            polys.extend(
                [
                    sh.Polygon([(u, v), (m, v), (far, b), (u, b)]),
                    sh.Polygon([(m, v), (a, v), (a, b), (far, b)]),
                ]
            )
        elif i == 1 or (i == 3 and rng.random() > orthogonal):
            center = (m, n)
            corners = [(u, v), (u, b), (a, b), (a, v), (u, v)]
            polys.extend(sh.Polygon([p, q, center]) for p, q in pairwise(corners))
        else:
            # A splayed gallery on the wall and two non-rectangular plinths.
            j = round(u + (a - u) * (0.3 + 0.25 * orthogonal))
            z = round(v + (b - v) * (0.22 + 0.36 * orthogonal))
            polys.extend(
                [
                    sh.Polygon([(u, v), (m, v), (j, z), (u, n)]),
                    sh.Polygon([(u, n), (j, z), (j, b), (u, b)]),
                    sh.Polygon([(m, v), (a, v), (a, b), (j, b), (j, z)]),
                ]
            )
    return polys, sites


def quantize(polys):
    # Intern the entire shared vertex graph before reconstructing any rings.
    vertices = {}
    out = []
    for p in polys:
        coords = [vertices.setdefault(pt, tuple(map(round, pt))) for pt in p.exterior.coords]
        out.append(sh.Polygon(coords))
    return out


def acceptable(polys, bounds, cfg):
    if not sh.is_valid(polys).all() or min(sh.area(polys)) < cfg.min_area:
        return False
    if min(sh.minimum_clearance(polys)) < cfg.min_wall:
        return False
    if sum(sh.area(polys)) != bounds.area or not sh.union_all(polys).equals(bounds):
        return False
    # Portal endpoints and T-junctions in modular bays also split walls.
    for axis in (0, 1):
        runs = {}
        for poly in polys:
            for a, b in pairwise(ring(poly)):
                if dist(a, b) < cfg.min_wall:
                    return False
                if a[axis] == b[axis]:
                    runs.setdefault(a[axis], set()).update((a[1 - axis], b[1 - axis]))
        for pos, coords in runs.items():
            # A wall can meet either a passage or the exit vestibule.
            widths = (cfg.passage // 2, 64) if pos in bounds.bounds[axis::2] else (None,)
            for r in widths:
                split = coords if r is None else coords | {-r, r}
                if any(b - a < cfg.min_wall for a, b in pairwise(sorted(split))):
                    return False
    return True


def subdivide(bounds, rng, cfg, orthogonal):
    for _ in range(160):
        if cfg.mode == "voronoi":
            n = max(10, round(bounds.area * cfg.density / 1024**2))
            polys, sites = voronoi(bounds, n, rng, cfg)
        else:
            polys, sites = tiles(bounds, rng, cfg, orthogonal)
        polys = quantize(polys)
        if acceptable(polys, bounds, cfg):
            return polys, sites
    raise ValueError(
        f"cannot satisfy geometry thresholds in {bounds.bounds}, reduce density or minimums"
    )
