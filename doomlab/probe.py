"""Drive the optional engine-linked probe and capture original indexed frames locally."""

import os
import subprocess
from itertools import pairwise
from math import ceil, dist
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

from .wad import ROOT, Wad, require


def commands(world):
    for i, room in enumerate(world["rooms"].values()):
        x, y = room["center"]
        yield f"T {x} {y} 0"
        yield f"V 0 0 {i}"
    paths = [r["path"] for r in world["routes"]]
    paths += [p[::-1] for p in paths]
    end = world["exit"]
    if not end["wall"]:
        yield from walk(paths)
        return
    paths.append([world["rooms"][end["room"]]["center"], end["use"]])
    yield from walk(paths)
    yield "X 0 0 0"


def walk(paths):
    for path in paths:
        yield f"T {path[0][0]} {path[0][1]} 0"
        for (x, y), (u, v) in pairwise(path):
            n = ceil(dist((x, y), (u, v)) / 8)
            for i in range(1, n + 1):
                yield f"M {round(x + (u - x) * i / n)} {round(y + (v - y) * i / n)} 0"
                if i in (n, n // 2):
                    yield "V 0 0 -1"


def run(world, iwad, path, dest=None):
    with TemporaryDirectory() as temp:
        result = subprocess.run(
            [
                ROOT / ".doomlab/probe",
                Path(iwad).resolve(),
                Path(path).resolve(),
                "-config",
                "probe.cfg",
                "-nomusic",
                *(["-reconstruct"] if world.get("format") == "doomlab-002" else []),
            ],
            input="\n".join(commands(world)) + "\n",
            check=False,
            capture_output=True,
            text=True,
            timeout=90,
            cwd=temp,
            env=dict(os.environ, HOME=temp, SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy"),
        )
        require(
            result.returncode == 0 and "PROBE " in result.stdout,
            f"probe failed ({result.returncode}) {result.stderr[-500:]}",
        )
        values = result.stdout.split("PROBE ")[-1].split()
        metrics = dict(
            zip(("moves", "frames", "planes", "drawsegs", "openings"), map(int, values[:5]))
        )
        metrics["render_cpu_ms"] = float(values[5])
        if dest:
            dest.mkdir(exist_ok=True, parents=True)
            palette = Wad(iwad).lumps["PLAYPAL"][:768]
            for i, k in enumerate(world["rooms"]):
                raw = (Path(temp) / f"view-{i}.raw").read_bytes()
                require(len(set(raw)) > 8, "blank framebuffer")
                image = Image.frombytes("P", (320, 200), raw)
                image.putpalette(palette)
                image.resize((640, 480), Image.Resampling.NEAREST).save(dest / f"{k}.png")
        return metrics
