"""Experiment 002. Compile the substrate once, with a self-contained graph."""

import argparse
import json
import math
import os
import struct
import subprocess
from itertools import combinations
from pathlib import Path
from random import Random
from tempfile import TemporaryDirectory

import shapely as sh
from shapely.affinity import affine_transform

from . import analysis, compiler, probe, validation
from .__main__ import GENERATED, play
from .geometry import Config, acceptable, quantize, voronoi
from .wad import ORDER, ROOT, Wad, raw_map, require
from .world import add, palette


def themes(profiles, walls):
    result = []
    used = set()
    for key in ("E1M1", "E2M2", "E3M3", "E1M7", "E2M6", "E3M5"):
        p = profiles[key]
        pal = palette(p, walls, used)
        # The sky-to-sky hack hides the upper wall of a closed cell.
        pal["ceiling"] = next(
            (flat for flat in p["materials"]["ceiling"] if flat != "F_SKY1"), pal["floor"]
        )
        pal["liquid"] = pal["liquid"] or "FWATER1"
        pal["light"] = min(208, max(144, round(p["measured"]["light"]["median"] / 16) * 16))
        pal["rise"] = min(12, max(8, round(p["inferred"]["step_rises"].get("median", 8))))
        pal["mass"] = round(4 + p["orthogonal"] * 10)
        result.append(dict(name=key, **pal))
    return result


def plan(profiles, walls, seed, density, rooms=4):
    require(rooms in (2, 4), "expected two or four rooms")
    # Local X follows the portal, local Y points from the hub into a chamber.
    # The four arms start beyond the half-width of the perpendicular rooms.
    portal = 704 if rooms == 4 else 320
    hub = 224 if rooms == 4 else 192
    center = portal + 640
    require(32 <= density <= 256 and 0 <= seed < 2**32, "density 32..256, seed uint32")
    cfg = Config(mode="voronoi", min_wall=1, min_area=1024, relax=2)
    world = {
        "format": "doomlab-002",
        "start": "A",
        "exit": {"wall": []},
        "rooms": {},
        "cells": [],
        "config": {
            "policy": "runtime-mutable",
            "seed": seed,
            "density": density,
            "passage": 96,
            "min_area": cfg.min_area,
            "min_wall": cfg.min_wall,
        },
        "profiles": themes(profiles, walls),
        "routes": [],
    }
    approaches = []
    for r, name in enumerate("ABCD"[:rooms]):
        sign = (-1, 1, 1, -1)[r]
        transform = (1, 0, 0, 1, 0, 0) if r < 2 else (0, 1, 1, 0, 0, 0)
        pal = world["profiles"][r]
        cy = sign * center
        world["rooms"][name] = {
            "center": (0, cy) if r < 2 else (cy, 0),
            "half": (640, 640),
            "profile": r,
            "portal_axis": "y" if r < 2 else "x",
            "portal": sign * portal,
        }
        approach = sh.box(-224, sign * hub, 224, sign * portal)
        approaches.append((name, affine_transform(approach, transform)))
        bounds = sh.box(-640, cy - 640, 640, cy + 640)
        rng = Random(f"{seed}/{name}")
        for _ in range(160):
            cells = quantize(voronoi(bounds, density, rng, cfg)[0])
            if acceptable(cells, bounds, cfg):
                break
        else:
            raise ValueError("no valid snapped partition, try a different seed")
        for poly in cells:
            x, y = poly.centroid.coords[0]
            lane = poly.intersects(sh.box(-56, cy - 640, 56, cy + 640)) or poly.intersects(
                sh.box(-240, -portal - 80, 240, portal + 80)
            )
            role = 0
            if not lane:
                if abs(x - 310 * sign) < 120 and abs(y - cy) < 300:
                    role = 1
                elif x * sign < 0:
                    role = 5 if y < cy else 3
                else:
                    role = 8
            f, c = {
                0: (0, 128),
                1: (16, 16),
                3: (16, 128),
                5: (-8, 128),
                8: (0, 192),
            }[role]
            flat = pal["alt"] if role in (3, 5) else pal["floor"]
            add(
                world,
                name,
                affine_transform(poly, transform),
                "mutable",
                [f, c, flat, pal["ceiling"], pal["light"], 0, 0],
                pal["wall"],
            )
            world["cells"][-1].update(kind=role, lane=lane)
    for a, b in combinations(world["rooms"], 2):
        path = [world["rooms"][a]["center"], (0, 0), world["rooms"][b]["center"]]
        world["routes"].append({"rooms": [a, b], "path": path})
    approaches.append(("hub", sh.box(-224, -hub, 224, hub)))
    for name, shape in approaches:
        pal = world["profiles"][0]
        add(
            world,
            "observation",
            shape,
            "protected",
            [0, 128, pal["floor"], pal["ceiling"], 192, 0, 0],
            pal["trim"],
        )
        world["cells"][-1].update(kind=0, lane=True, zone=name)
    return world


def metadata(world, wad):
    # IDs are record ordinals. Endpoints and originals reference the signed map
    # records directly. Derive adjacency from the single authoritative edge list.
    out = bytearray(
        struct.pack(
            "<4sIHHHH",
            b"V002" if len(world["rooms"]) == 2 else b"V003",
            world["config"]["seed"],
            world["config"]["density"],
            len(world["cells"]),
            len(world["boundaries"]),
            len(world["profiles"]),
        )
    )
    for p in world["profiles"]:
        out.extend(struct.pack("<4s4B", p["name"].encode(), p["light"], p["rise"], p["mass"], 0))
        for key in ("floor", "ceiling", "alt", "liquid", "wall", "accent"):
            out.extend(struct.pack("<8s", p[key].encode()))
    ids = {}
    for i, cell in enumerate(world["cells"]):
        ids[cell["id"]] = i
        poly = sh.Polygon(cell["vertices"])
        cell.update(area=poly.area, perimeter=poly.length, centroid=poly.centroid.coords[0])
        out.extend(struct.pack("<HBB", cell["sector"], cell["kind"], int(cell["lane"])))
    mutable = len(world["rooms"]) * world["config"]["density"]
    for e in world["boundaries"]:
        a, b = e["points"]
        portal = ids[e["front"]] < mutable <= ids.get(e["back"], -1)
        e.update(
            length=math.dist(a, b),
            angle=math.atan2(b[1] - a[1], b[0] - a[0]),
            midpoint=[(x + y) / 2 for x, y in zip(a, b)],
            portal=portal,
        )
        out.extend(
            struct.pack("<HHhH", e["line"], ids[e["front"]], ids.get(e["back"], -1), int(portal))
        )
    checksum = 2166136261
    for byte in b"".join(wad.lumps[k] for k in ORDER) + out:
        checksum = ((checksum ^ byte) * 16777619) & 0xFFFFFFFF
    return out + struct.pack("<I", checksum)


def generate(
    iwad, profiles, seed, density, measure=False, dest=GENERATED / "reconstruction", *, rooms=4
):
    resources = Wad(iwad).resources()
    dest.mkdir(parents=True, exist_ok=True)
    stem = "hub" if rooms == 4 else "rooms"
    path = dest / f"{stem}-{density}.wad"
    report_path = path.with_suffix(".json")
    for target in (path, report_path):
        require(target.resolve() != iwad.resolve() and not target.is_symlink(), "unsafe lab output")
    if path.exists() or report_path.exists():
        require(
            report_path.is_file()
            and json.loads(report_path.read_text()).get("format") == "doomlab-002",
            "refusing unrelated output",
        )
        if path.exists():
            require("DLAB002" in Wad(path, b"PWAD").lumps, "not a reconstruction PWAD")
    with TemporaryDirectory(dir=dest) as folder:
        temp = Path(folder) / path.name
        attempts = 48 if rooms == 4 else 10
        for attempt in range(attempts):
            world = plan(profiles, resources[0], seed, density, rooms)
            try:
                compiler.build(world, temp)
                world["stats"] = validation.validate(temp, world, resources, True)
                break
            except ValueError:
                if attempt + 1 == attempts:
                    raise
                seed = (seed + 1) % 2**32
        wad = Wad(temp, b"PWAD")
        temp.write_bytes(raw_map(wad.read_map("E1M1"), metadata(world, wad)))
        if measure:
            world["stats"]["probe"] = probe.run(world, iwad, temp, dest / f"{stem}-views-{density}")
        report = temp.with_suffix(".json")
        report.write_text(json.dumps(world, indent=2) + "\n")
        temp.replace(path)
        report.replace(path.with_suffix(".json"))
    print(path, seed, world["stats"], flush=True)
    return path


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--iwad", type=Path, default=os.getenv("DOOMLAB_IWAD", ROOT / "DOOM.WAD"))
    parser.add_argument("--rooms", type=int, choices=(2, 4), default=4)
    parser.add_argument("--density", type=int, default=64)
    parser.add_argument("--seed", type=int, default=1993)
    parser.add_argument("--suite", action="store_true")
    parser.add_argument("--probe", action="store_true")
    parser.add_argument("--play", action="store_true")
    parser.add_argument("options", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    if args.probe:
        subprocess.run([ROOT / "tests/build-probe.sh"], check=True)
    profiles = analysis.analyze(Wad(args.iwad), GENERATED / "profiles")
    for density in (32, 64, 128, 256) if args.suite else [args.density]:
        path = generate(args.iwad, profiles, args.seed, density, args.probe, rooms=args.rooms)
    if args.play:
        options = args.options[1:] if args.options[:1] == ["--"] else args.options
        play(args.iwad, path, "-reconstruct", "-nomusic", *options)


if __name__ == "__main__":
    main()
