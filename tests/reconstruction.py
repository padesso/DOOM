"""Run the Mac engine with licensed local data. Nothing here is redistributed."""

import json
import os
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

from doomlab import analysis
from doomlab.reconstruct import GENERATED, generate
from doomlab.wad import ORDER, ROOT, Wad, raw_map, require


def corrupt(path):
    wad = Wad(path, b"PWAD")
    raw = wad.lumps["DLAB002"]
    yield raw[:19]
    yield b"BAD!" + raw[4:]
    yield raw[:-1] + bytes([raw[-1] ^ 1])
    # Exercise semantic validation beyond the map binding.
    edges = 352 + 4 * len(wad.read_map("E1M1")["SECTORS"])
    for offset in (8, 16, 24, 352, 356, edges, edges + 2, edges + 6):
        data = bytearray(raw[:-4])
        data[offset : offset + 2] = b"\xfe\xff"
        h = 2166136261
        for byte in b"".join(wad.lumps[k] for k in ORDER) + data:
            h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
        yield data + struct.pack("<I", h)


def main():
    mode = sys.argv[1]
    full = mode == "full"
    binary = ROOT / ".doomlab" / ("rooms-asan" if mode == "asan" else "rooms")
    iwad = Path(os.getenv("DOOMLAB_IWAD", ROOT / "DOOM.WAD")).resolve()
    wad = Wad(iwad)
    profiles = analysis.analyze(wad, GENERATED / "profiles")
    output = GENERATED / "reconstruction"
    with TemporaryDirectory() as directory:
        temp = Path(directory)

        def run(path, *options):
            p = subprocess.run(
                [binary, iwad, path, "-config", "test.cfg", "-nomusic", *options],
                check=False,
                cwd=temp,
                env=dict(
                    os.environ, HOME=directory, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy"
                ),
                capture_output=True,
                text=True,
                timeout=120,
            )
            require(p.returncode == 0, p.stderr[-1200:])
            return p

        baseline = run("-", "-baseline")
        require("BASELINE" in baseline.stdout, "IWAD check missing")
        print(baseline.stdout.splitlines()[-1])
        legacy = generate(iwad, profiles, 1993, 64, True, dest=temp, rooms=2)
        legacy_run = run(legacy, "-reconstruct", "-traverse", "-legacy")
        require("TRAVERSAL 2 " in legacy_run.stdout, "missing two-room traversal")
        report = {}
        for count in (64, 32, 128, 256) if full else (64,):
            path = generate(iwad, profiles, 1993, count, True)
            traversal = run(path, "-reconstruct", "-traverse")
            require("TRAVERSAL 12 " in traversal.stdout, "missing hub traversal")
            print(traversal.stdout.splitlines()[-1])
            args = ["-reconstruct"]
            if full or mode == "asan":
                args.append("-stress")
            if count == 64:
                args.append("-capture")
                m = Wad(path, b"PWAD").read_map("E1M1")
                bad = temp / "bad.wad"
                for data in corrupt(path):
                    bad.write_bytes(raw_map(m, data))
                    require(
                        "DLAB002 disabled" in run(bad, "-reconstruct", "-reject").stderr,
                        "missing diagnostic",
                    )
            result = run(path, *args)
            lines = [
                s
                for s in result.stdout.splitlines()
                if s.startswith(("SOLUTIONS", "STRESS", "ROOMS", "MEMORY"))
            ]
            require(any(s.startswith("ROOMS") for s in lines), "engine check missing")
            report[count] = lines
            print("\n".join(lines), flush=True)
        if mode == "asan":
            # Short oblique segs in these layouts exercise both half-turn
            # tangent wrap and unsigned fine-angle indexing in the renderer.
            for seed in (42, 2027):
                for count in (32, 64, 128, 256):
                    path = generate(iwad, profiles, seed, count, dest=temp)
                    result = run(path, "-reconstruct", "-euclidean", "-jitter", ".17", "-retain")
                    report[f"{seed}/{count}"] = result.stdout.splitlines()[-1]
        for i in range(5):
            pixels = (temp / f"wave-{i}.raw").read_bytes()
            require(len(set(pixels)) > 8, "blank frame")
            image = Image.frombytes("P", (320, 200), pixels)
            image.putpalette(wad.lumps["PLAYPAL"][:768])
            image.resize((640, 480), Image.Resampling.NEAREST).save(output / f"wave-{i}.png")
        (output / f"{mode}.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
