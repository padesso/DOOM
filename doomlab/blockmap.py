"""Verify the classic collision grid against the final directed linedefs."""

import struct
from fractions import Fraction
from itertools import pairwise

from .wad import require

SIZE = 128


def crossed(a, b):
    # Split at exact grid crossings. A midpoint identifies the block occupied
    # between cuts, even for a segment that clips a corner by less than a unit.
    cuts = {Fraction(0), Fraction(1)}
    for start, end in zip(a, b):
        lo, hi = sorted((start, end))
        for grid in range((lo // SIZE + 1) * SIZE, hi, SIZE):
            cuts.add(Fraction(grid - start, end - start))
    for left, right in pairwise(sorted(cuts)):
        t = (left + right) / 2
        yield tuple((u + t * (v - u)) // SIZE for u, v in zip(a, b))
    for point in (a, b):
        yield tuple(n // SIZE for n in point)


def read_grid(m):
    data = m["BLOCKMAP"]
    require(8 < len(data) <= 65534 and len(data) % 2 == 0, "BLOCKMAP signed word budget")
    words = struct.unpack(f"<{len(data) // 2}h", data)
    x, y, w, h = words[:4]
    end = 4 + w * h
    require(w > 0 and h > 0 and end < len(words), "BLOCKMAP size")
    require(
        all(x <= u < x + SIZE * w and y <= v < y + SIZE * h for u, v in m["VERTEXES"]),
        "BLOCKMAP extent",
    )
    lists = {}
    for offset in set(words[4:end]):
        require(end <= offset < len(words) and words[offset] == 0, "BLOCKMAP offset")
        p = offset + 1
        while p < len(words) and words[p] != -1:
            require(0 <= words[p] < len(m["LINEDEFS"]), "BLOCKMAP line")
            p += 1
        require(p < len(words), "BLOCKMAP terminator")
        lists[offset] = frozenset(words[offset + 1 : p])
    return words[:4], [lists[p] for p in words[4:end]]


def coverage(m, *, complete=False):
    header, blocks = read_grid(m)
    x, y, w, _ = header
    vertices = [(u - x, v - y) for u, v in m["VERTEXES"]]
    additions = 0
    for index, (a, b, *_) in enumerate(m["LINEDEFS"]):
        require(0 <= a < len(vertices) and 0 <= b < len(vertices), "line vertex")
        for bx, by in crossed(vertices[a], vertices[b]):
            pos = bx + w * by
            if index not in blocks[pos]:
                require(complete, f"BLOCKMAP missing line {index} at ({bx},{by})")
                blocks[pos] = blocks[pos] | {index}
                additions += 1
    if additions:
        # Preserve the builder's conservative extras and shared list compression.
        words = [*header] + [0] * len(blocks)
        offsets = {}
        for pos, lines in enumerate(blocks):
            if lines not in offsets:
                offsets[lines] = len(words)
                words.extend((0, *sorted(lines), -1))
            words[4 + pos] = offsets[lines]
        require(len(words) <= 32767, "completed BLOCKMAP exceeds signed word budget")
        m["BLOCKMAP"] = struct.pack(f"<{len(words)}h", *words)
    return additions
