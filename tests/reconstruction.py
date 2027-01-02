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
from doomlab.wad import ROOT, Wad, raw_map, require


def rebound(rows, metadata):
    # Bind the modified records to the exact classic payloads the engine reads.
    classic = raw_map(rows)
    directory = struct.unpack_from("<I", classic, 8)[0]
    h = 2166136261
    for byte in classic[12:directory] + metadata:
        h = ((h ^ byte) * 16777619) & 0xFFFFFFFF
    return raw_map(rows, metadata + struct.pack("<I", h))


def corrupt(path):
    wad = Wad(path, b"PWAD")
    rows = wad.read_map("E1M1")
    raw = wad.lumps["DLAB002"]
    yield raw_map(rows, raw[:19]), "expected bounded lump"
    yield raw_map(rows, b"BAD!" + raw[4:]), "unknown reconstruction layout"
    yield raw_map(rows, raw[:-1] + bytes([raw[-1] ^ 1])), "checksum mismatch"

    # A maximum-size lump must reach the count checks even on a small map.
    maximum = 20 + 56 * 6 + 4 * (4 * 256 + 5) + 8 * 4096
    yield raw_map(rows, raw.ljust(maximum, b"\0")), "invalid counts or length"
    yield raw_map(rows, raw.ljust(maximum + 1, b"\0")), "expected bounded lump"

    cells = 16 + 56 * 6
    hub = len(rows["SECTORS"]) - 1
    edges = cells + 4 * (hub + 1)
    for offset, reason in (
        (8, "invalid counts"),
        (16, "invalid theme"),
        (24, "invalid theme"),
        (cells, "invalid sector mapping"),
        (cells + 4, "invalid sector mapping"),
        (edges, "invalid edge index"),
        (edges + 2, "invalid edge index"),
        (edges + 6, "wrong portal flag"),
    ):
        data = bytearray(raw[:-4])
        data[offset : offset + 2] = b"\xfe\xff"
        yield rebound(rows, data), reason

    # Keep every ID in range. The hub and all cells bordering an approach
    # must be protected, even when the physical sector starts open.
    data = bytearray(raw[:-4])
    data[cells + 4 * hub + 3] = 0
    yield rebound(rows, data), "invalid observation zone"
    records = list(struct.iter_unpack("<4H", raw[edges:-4]))
    portal = next(front for _, front, _, flag in records if flag)
    data = bytearray(raw[:-4])
    data[cells + 4 * portal + 3] = 0
    yield rebound(rows, data), "invalid portal"

    # Reverse one approach-to-hub edge in both the map and the extension.
    # Swapping the endpoints and sides preserves the two sector outlines.
    i = next(i for i, edge in enumerate(records) if edge[2] == hub)
    line, front, back, flag = records[i]
    a, b, flags, special, tag, right, left = rows["LINEDEFS"][line]
    rows["LINEDEFS"][line] = (b, a, flags, special, tag, left, right)
    data = bytearray(raw[:-4])
    struct.pack_into("<4H", data, edges + 8 * i, line, back, front, flag)
    yield rebound(rows, data), "invalid hub edge"


def corrupt_paths(path, count):
    wad = Wad(path, b"PWAD")
    rows = wad.read_map("E1M1")
    raw = wad.lumps["DLAB002"]
    cells = 16 + 56 * 6
    edges = cells + len(rows["SECTORS"]) * 4
    records = list(struct.iter_unpack("<4H", raw[edges:-4]))
    portal = next(record for record in records if record[3])
    for cell, reason in (
        (6 * count + 1, "invalid path section"),
        (portal[1], "invalid path connection"),
    ):
        data = bytearray(raw[:-4])
        data[cells + cell * 4 + 3] = 0
        yield rebound(rows, data), reason

    # A 129-cell layout still fits the legacy sector budget. Match the
    # physical and declared sizes so the V004 density guard must reject it.
    extra = 6 * (129 - count)
    oversized = dict(rows, SECTORS=rows["SECTORS"] + [rows["SECTORS"][0]] * extra)
    data = bytearray(raw[:-4])
    struct.pack_into("<HH", data, 8, 129, len(oversized["SECTORS"]))
    data[edges:edges] = bytes(4 * extra)
    yield rebound(oversized, data), "invalid counts or length"

    # Reverse the shared boundary between adjacent slices without changing
    # either sector outline. The parser requires increasing slice order.
    i = next(i for i, (_, a, b, _) in enumerate(records) if a >= 6 * count and b == a + 3)
    line, front, back, flag = records[i]
    a, b, flags, special, tag, right, left = rows["LINEDEFS"][line]
    reversed_link = dict(rows, LINEDEFS=rows["LINEDEFS"].copy())
    reversed_link["LINEDEFS"][line] = (b, a, flags, special, tag, left, right)
    data = bytearray(raw[:-4])
    struct.pack_into("<4H", data, edges + i * 8, line, back, front, flag)
    yield rebound(reversed_link, data), "invalid path connection"

    # An overlapping doorway edge and its reverse cancel in signed area,
    # preserving each rectangle while increasing the total opening span.
    line, front, back, flag = portal
    a, b, *sides = rows["LINEDEFS"][line]
    data = bytearray(raw[:-4])
    for pair in [(a, b), (b, a)]:
        data.extend(struct.pack("<4H", len(rows["LINEDEFS"]), front, back, flag))
        rows["LINEDEFS"].append((*pair, *sides))
    struct.pack_into("<H", data, 12, len(rows["LINEDEFS"]))
    yield rebound(rows, data), "incomplete room connection"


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
        bad = temp / "bad.wad"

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
            require(p.returncode == 0, f"probe exited {p.returncode}: {p.stderr[-1200:]}")
            return p

        baseline = run("-", "-baseline")
        require("BASELINE" in baseline.stdout, "IWAD check missing")
        print(baseline.stdout.splitlines()[-1])
        legacy = generate(iwad, profiles, 1993, 64, True, dest=temp, rooms=2)
        legacy_run = run(legacy, "-reconstruct", "-traverse", "-legacy")
        require("TRAVERSAL 2 " in legacy_run.stdout, "missing two-room traversal")
        report = {}
        for count in (64, 32, 128, 256) if full else (64,):
            path = generate(iwad, profiles, 1993, count, True, rooms=4)
            traversal = run(path, "-reconstruct", "-traverse")
            require("TRAVERSAL 12 " in traversal.stdout, "missing hub traversal")
            print(traversal.stdout.splitlines()[-1])
            args = ["-reconstruct"]
            if full or mode == "asan":
                args.append("-stress")
            if count == 64:
                args.append("-capture")
                for payload, reason in corrupt(path):
                    bad.write_bytes(payload)
                    error = run(bad, "-reconstruct", "-reject").stderr
                    require(
                        "DLAB002 disabled" in error and reason in error, f"{reason}: {error[-300:]}"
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
                    path = generate(iwad, profiles, seed, count, dest=temp, rooms=4)
                    result = run(path, "-reconstruct", "-euclidean", "-jitter", ".17", "-retain")
                    report[f"{seed}/{count}"] = result.stdout.splitlines()[-1]
        for count in (64, 32, 128) if full or mode == "asan" else (64,):
            path = generate(iwad, profiles, 1993, count, True)
            if count == 64:
                for payload, reason in corrupt_paths(path, count):
                    bad.write_bytes(payload)
                    error = run(bad, "-reconstruct", "-reject").stderr
                    require(reason in error, f"{reason}: {error[-300:]}")
            flags = ["-capture"] if count == 64 else ["-euclidean", "-jitter", ".17"]
            result = run(path, "-reconstruct", "-paths", *flags)
            require("PATHS 14 " in result.stdout, "missing path traversal")
            report[f"paths/{count}"] = result.stdout.splitlines()[-1]
            print(report[f"paths/{count}"], flush=True)
        # The first-person camera stays fixed at each end for these pairs.
        for i in (5, 7):
            first, last = [(temp / f"wave-{j}.raw").read_bytes() for j in (i, i + 1)]
            delta = sum(a != b for a, b in zip(first, last)) / len(first)
            print(f"Path view {i}: {delta:.1%} of pixels changed")
            require(delta > 0.2, "path transition barely visible")
        for i in range(9):
            pixels = (temp / f"wave-{i}.raw").read_bytes()
            require(len(set(pixels)) > 8, "blank frame")
            image = Image.frombytes("P", (320, 200), pixels)
            image.putpalette(wad.lumps["PLAYPAL"][:768])
            image.resize((640, 480), Image.Resampling.NEAREST).save(output / f"wave-{i}.png")
        (output / f"{mode}.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
