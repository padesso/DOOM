"""Synthetic maps in fast tests. Full qualification uses local, licensed data."""

import json
import os
import random
import struct
import unittest
from itertools import pairwise
from pathlib import Path
from tempfile import TemporaryDirectory

import shapely as sh

from doomlab import analysis, blockmap, compiler, geometry, probe, report, validation
from doomlab.geometry import MODES, Config
from doomlab.wad import ROOT, Wad, raw_map
from doomlab.world import layout, plan

WALLS = {
    "WALL": (64, 128),
    "METAL1": (64, 128),
    "SUPPORT3": (64, 128),
    "SW1EXIT": (32, 72),
    "EXITSTON": (64, 128),
}
FLATS = {"FLAT", "CEIL5_1"}


def fixture():
    # One sector, two equal disconnected squares.
    vertices = [(x + dx, y) for dx in [0, 512] for x, y in [(0, 0), (0, 128), (128, 128), (128, 0)]]
    return dict(
        VERTEXES=vertices,
        LINEDEFS=[(i, i + 1 if i % 4 != 3 else i - 3, 1, 0, 0, i, -1) for i in range(8)],
        SIDEDEFS=[(0, 0, "-", "-", "WALL", 0)] * 8,
        SECTORS=[(0, 128, "FLAT", "CEIL5_1", 160, 0, 0)],
    )


def sample(cfg=Config(), count=4):
    profiles = {f"E1M{i + 1}": analysis.profile(f"E1M{i + 1}", fixture()) for i in range(count)}
    return plan(profiles, WALLS, cfg)


class LabTests(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "test.wad"

    def test_directory_and_profile(self):
        raw = raw_map(fixture()).replace(b"PWAD", b"IWAD", 1).replace(b"E1M1", b"E3M9")
        self.path.write_bytes(raw)
        wad = Wad(self.path)
        self.assertEqual(list(wad.maps), ["E3M9"])
        result = analysis.profile("E3M9", wad.read_map("E3M9"))
        self.assertEqual(result["components"], 2)
        self.assertEqual(result["materials"]["wall"], {"WALL": 128 * 128 * 8})
        self.assertEqual(result["materials"]["floor"], {"FLAT": 2 * 128**2})
        self.assertEqual(result["measured"]["light"]["mean"], 160)
        self.path.write_bytes(raw[:-1])
        with self.assertRaisesRegex(ValueError, "directory"):
            Wad(self.path)

    def test_subdivision(self):
        box = sh.box(-512, -512, 512, 512)
        for mode in MODES:
            for seed in (42, 1993):
                cfg = Config(mode, seed, distribution="random" if seed == 42 else "poisson")
                polys, sites = geometry.subdivide(box, random.Random(seed), cfg, 0.8)
                self.assertTrue(geometry.acceptable(polys, box, cfg))
                self.assertEqual(bool(sites), mode != "orthogonal")
                self.assertTrue(
                    all(x == int(x) and y == int(y) for p in polys for x, y in p.exterior.coords)
                )
                angles = [
                    a[0] != b[0] and a[1] != b[1]
                    for p in polys
                    for a, b in pairwise(geometry.ring(p))
                ]
                self.assertEqual(any(angles), mode != "orthogonal")
                if mode == "mixed":
                    self.assertTrue({3, 4} <= set(len(geometry.ring(p)) - 1 for p in polys))
        self.assertFalse(geometry.acceptable([box, box], box, Config()))

    def test_deterministic_boundaries(self):
        world = sample()
        raw = compiler.compile_map(world)
        self.assertEqual(raw, compiler.compile_map(sample()))
        self.assertNotEqual(raw, compiler.compile_map(sample(Config(seed=2027))))
        self.assertEqual(len(world["cells"]), len({c["sector"] for c in world["cells"]}))
        self.assertTrue(all(c["neighbors"] for c in world["cells"]))
        self.assertEqual(validation.navigation(world)["reachable"], 4)
        static = sample(Config(policy="static"))
        self.assertLess(len(compiler.compile_map(static)), len(raw))
        self.assertEqual([c["id"] for c in world["cells"]], [c["id"] for c in static["cells"]])

    def test_blocked_step_and_narrow_passage(self):
        world = sample()
        compiler.compile_map(world)
        state = next(c["state"] for c in world["cells"] if c["role"] == "doorway")
        state[:2] = [25, 96]
        with self.assertRaisesRegex(ValueError, "one-way"):
            validation.navigation(world)
        state[:2] = [0, 80]
        world["config"]["passage"] = 160
        with self.assertRaisesRegex(ValueError, "narrow"):
            validation.navigation(world)

    def test_bsp_and_mappings(self):
        world = sample(Config("voronoi"))
        compiler.build(world, self.path)
        validation.validate(self.path, world, (WALLS, FLATS), True)
        before = self.path.read_bytes()
        compiler.build(sample(Config("voronoi")), self.path)
        self.assertEqual(self.path.read_bytes(), before)
        with self.assertRaisesRegex(ValueError, "material"):
            validation.validate(self.path, world, ({}, FLATS))
        m = Wad(self.path, b"PWAD").read_map("E1M1")
        self.assertEqual(len(m["VERTEXES"]), len(set(m["VERTEXES"])))
        # Simulate a builder reordering sectors and linedefs.
        n = len(m["SECTORS"])
        m["SECTORS"].reverse()
        m["SIDEDEFS"] = [(*s, n - i - 1) for *s, i in m["SIDEDEFS"]]
        m["LINEDEFS"].reverse()
        validation.reconcile(world, m, (WALLS, FLATS), True)
        validation.reconcile(world, m, (WALLS, FLATS), False)
        a, b, *rest = m["LINEDEFS"][0]
        m["LINEDEFS"][0] = (b, a, *rest)
        with self.assertRaisesRegex(ValueError, "orientation"):
            validation.reconcile(world, m, (WALLS, FLATS), False)
        m = Wad(self.path, b"PWAD").read_map("E1M1")
        m["SSECTORS"][0] = (0, 0)
        with self.assertRaisesRegex(ValueError, "subsector"):
            validation.bsp(m)
        m["BLOCKMAP"] = bytes(65536)
        with self.assertRaisesRegex(ValueError, "BLOCKMAP"):
            validation.limits(m)
        m["VERTEXES"] = [(0, 0)] * 32768
        with self.assertRaisesRegex(ValueError, "VERTEXES"):
            validation.limits(m)

    def test_blockmap_spatial_coverage(self):
        # Both lines remain present globally when two block offsets swap.
        m = dict(
            VERTEXES=[(5, 5), (100, 100), (135, 5), (210, 100)],
            LINEDEFS=[(0, 1), (2, 3)],
            BLOCKMAP=struct.pack("<12h", 0, 0, 2, 1, 9, 6, 0, 0, -1, 0, 1, -1),
        )
        with self.assertRaisesRegex(ValueError, "BLOCKMAP missing line"):
            blockmap.coverage(m)
        self.assertEqual(blockmap.coverage(m, complete=True), 2)
        self.assertEqual(blockmap.coverage(m), 0)
        # Short diagonal corner crossing missed by the classic builder.
        self.assertIn((36, 87), set(blockmap.crossed((4696, 11266), (4560, 11262))))

    def test_profile_identity(self):
        root = self.path.parent
        dest = root / "reports"
        dest.mkdir()
        profiles = {"E1M1": analysis.profile("E1M1", fixture())}
        run = {"source": report.source_id(profiles), "rooms": {"E1M1": {}}}
        (dest / "previous.json").write_text(json.dumps(run))
        report.write_index(root, profiles)
        self.assertIn('"previous":', (dest / "index.html").read_text())
        profiles["E1M1"]["measured"]["light"]["mean"] = 100
        report.write_index(root, profiles)
        self.assertNotIn('"previous":', (dest / "index.html").read_text())

    def test_partial_districts(self):
        for counts in [(4, 9), (1, 1, 1, 1), (5, 2, 8, 3), (9, 9, 9)]:
            keys = [f"E{ep}M{i + 1}" for ep, count in enumerate(counts, 1) for i in range(count)]
            coords, links = layout(keys, random.Random(1993), 2048)
            self.assertEqual(len(set(coords.values())), len(keys))
            self.assertGreaterEqual(len(links), len(keys) - 1)
            for a, b in links:
                self.assertEqual(sum(abs(u - v) for u, v in zip(coords[a], coords[b])), 2048)

    def test_collapsed_split(self):
        m = {
            "VERTEXES": [(1, 1), (2, 2), (1, 1)],
            "LINEDEFS": [(0, 1)],
            "SEGS": [(0, 2), (2, 1)],
            "SSECTORS": [(2, 0)],
        }
        compiler.compact_splits(m)
        self.assertEqual(m["SEGS"], [(0, 1)])
        self.assertEqual(m["SSECTORS"], [(1, 0)])
        m.update(VERTEXES=[(1, 1), (1, 1)], SEGS=[(0, 1)])
        with self.assertRaises(compiler.CollapsedLeaf):
            compiler.compact_splits(m)


@unittest.skipUnless(os.getenv("DOOMLAB_FULL"), "run ./check-lab.sh full for engine tests")
class LocalIntegration(unittest.TestCase):
    def test_worlds(self):
        path = Path(os.getenv("DOOMLAB_IWAD", ROOT / "DOOM.WAD"))
        wad = Wad(path)
        with TemporaryDirectory() as tmp:
            profiles = analysis.analyze(wad, Path(tmp))
            self.assertEqual(set(profiles), set(wad.maps))
            target = Path(tmp) / "world.wad"
            for mode in MODES:
                for seed in (42, 2027):
                    with self.subTest(mode=mode, seed=seed):
                        cfg = Config(mode, seed, distribution="random" if seed == 42 else "poisson")
                        world = plan(profiles, wad.resources()[0], cfg)
                        compiler.build(world, target)
                        result = validation.validate(target, world, wad.resources(), True)
                        self.assertEqual(result["navigation"]["reachable"], len(profiles))
                        self.assertFalse(result["navigation"]["isolated"])
                        validation.validate(target, json.loads(json.dumps(world)), wad.resources())
                        stats = probe.run(world, path, target)
                        self.assertGreaterEqual(stats["frames"], 8 * len(profiles))
                        self.assertGreater(stats["moves"], 0)
