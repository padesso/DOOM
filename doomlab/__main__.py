"""Experiment 001 command line."""

import argparse
import json
import os
import re
import subprocess
from dataclasses import fields
from pathlib import Path
from tempfile import TemporaryDirectory

from . import analysis, compiler, probe, report, validation
from .geometry import MODES, Config
from .wad import ROOT, Wad, require
from .world import plan

GENERATED = ROOT / "generated"


def play(iwad, path, *options):
    # A private search directory prevents doom2.wad taking precedence over
    # the selected IWAD. This is only a temporary symlink.
    with TemporaryDirectory() as folder:
        name = "doomu.wad" if "E4M1" in Wad(iwad).maps else "doom.wad"
        (Path(folder) / name).symlink_to(iwad.resolve())
        saves = GENERATED / "play" / path.stem
        saves.mkdir(exist_ok=True, parents=True)
        subprocess.run(
            [
                ROOT / "linuxdoom-1.10/macos/doom",
                "-file",
                path.resolve(),
                "-warp",
                "1",
                "1",
                "-nomouse",
                *options,
            ],
            cwd=saves,
            input=b"\n",
            env=dict(os.environ, DOOMWADDIR=folder),
            check=True,
        )


def generate(iwad, profiles, config, path, measure):
    require(
        path.suffix.lower() == ".wad" and re.fullmatch("[A-Za-z0-9_-]+", path.stem),
        "invalid output filename",
    )
    require(
        path.resolve() != iwad.resolve() and not path.is_symlink(),
        "refusing IWAD or symlink output",
    )
    metadata = path.with_suffix(".json")
    if path.exists() or metadata.exists():
        require(metadata.is_file() and not metadata.is_symlink(), "output lacks lab metadata")
        previous = json.loads(metadata.read_text())
        require(previous.get("format") == "doomlab-001", "refusing unrelated output")
        if path.exists():
            Wad(path, b"PWAD")
    resources = Wad(iwad).resources()
    world = plan(profiles, resources[0], config)
    path.parent.mkdir(exist_ok=True, parents=True)
    with TemporaryDirectory(dir=path.parent) as folder:
        temp = Path(folder) / path.name
        compiler.build(world, temp)
        stats = validation.validate(temp, world, resources, update=True)
        if measure:
            stats["probe"] = probe.run(world, iwad, temp, GENERATED / "previews" / path.stem)
        world["stats"] = stats
        report.write_atlas(world, temp, GENERATED, profiles)
        sidecar = temp.with_suffix(".json")
        sidecar.write_text(json.dumps(world, indent=2) + "\n")
        temp.replace(path)
        sidecar.replace(path.with_suffix(".json"))
    print(path, stats, flush=True)


def main():
    parser = argparse.ArgumentParser(prog="python -m doomlab")
    sub = parser.add_subparsers(dest="command", required=True)
    for cmd in ("analyze", "generate", "validate", "play", "suite"):
        p = sub.add_parser(cmd)
        p.add_argument("--iwad", type=Path, default=os.getenv("DOOMLAB_IWAD", ROOT / "DOOM.WAD"))
        if cmd in ("validate", "play"):
            p.add_argument("path", type=Path)
        if cmd in ("generate", "validate", "suite"):
            p.add_argument(
                "--probe", action="store_true", help="exercise native renderer and movement"
            )
        if cmd in ("generate", "suite"):
            for f in fields(Config):
                if f.type == int:
                    p.add_argument("--" + f.name.replace("_", "-"), default=f.default, type=int)
            p.add_argument("--distribution", choices=["random", "poisson"], default="poisson")
            p.add_argument("--policy", choices=["mutable", "static"], default="mutable")
            if cmd == "generate":
                p.add_argument("--mode", choices=MODES, default="hybrid")
                p.add_argument("--output", type=Path)
    args = parser.parse_args()
    iwad = args.iwad
    wad = Wad(iwad)
    if getattr(args, "probe", False):
        subprocess.run([ROOT / "tests/build-probe.sh"], check=True)
    if args.command in ("validate", "play"):
        world = json.loads(args.path.with_suffix(".json").read_text())
        stats = validation.validate(args.path, world, wad.resources())
        if args.command == "play":
            play(iwad, args.path)
        else:
            if args.probe:
                stats["probe"] = probe.run(world, iwad, args.path)
            print(stats)
        return
    profiles = analysis.analyze(wad, GENERATED / "profiles")
    print(f"{len(profiles)} maps · {GENERATED}/profiles", flush=True)
    if args.command == "analyze":
        report.write_index(GENERATED, profiles)
        return
    for mode in MODES if args.command == "suite" else [args.mode]:
        config = Config(
            mode=mode, **{f.name: getattr(args, f.name) for f in fields(Config) if f.name != "mode"}
        )
        suffix = "-static" if config.policy == "static" else ""
        output = getattr(args, "output", None) or GENERATED / "wads" / f"{mode}{suffix}.wad"
        generate(iwad, profiles, config, output, args.probe)


if __name__ == "__main__":
    main()
