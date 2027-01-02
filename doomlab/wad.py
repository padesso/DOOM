"""Classic little-endian Doom records. Never write resource lumps."""

import re
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ORDER = "THINGS LINEDEFS SIDEDEFS VERTEXES SEGS SSECTORS NODES SECTORS REJECT BLOCKMAP".split()
FORMATS = dict(zip(ORDER, ["5h", "7h", "hh8s8s8sh", "hh", "6h", "hh", "12h2H", "hh8s8s3h"]))
DIRECTORY = struct.Struct("<ii8s")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def name(b):
    return b.partition(b"\0")[0].decode("ascii").upper()


def records(key, data):
    fmt = struct.Struct("<" + FORMATS[key])
    require(len(data) % fmt.size == 0, f"partial {key} record")
    return [
        tuple(name(v) if isinstance(v, bytes) else v for v in row) for row in fmt.iter_unpack(data)
    ]


def pack(key, rows):
    fmt = struct.Struct("<" + FORMATS[key])
    return b"".join(
        fmt.pack(*(v.encode("ascii") if isinstance(v, str) else v for v in row)) for row in rows
    )


class Wad:
    def __init__(self, path, kind=b"IWAD"):
        data = Path(path).read_bytes()
        require(len(data) >= 12, "short WAD")
        tag, n, pos = struct.unpack_from("<4sii", data)
        require(tag == kind and 0 < n and 12 <= pos <= len(data) - 16 * n, "invalid directory")
        self.names, self.data = [], []
        for offset, length, raw in DIRECTORY.iter_unpack(data[pos : pos + 16 * n]):
            require(0 <= offset <= offset + length <= len(data), "bad lump span")
            self.names.append(name(raw))
            self.data.append(data[offset : offset + length])
        self.lumps = dict(zip(self.names, self.data))
        self.maps = {
            key: i
            for i, key in enumerate(self.names)
            if re.fullmatch(r"E[1-9]M[1-9]", key) and self.names[i + 1 : i + 11] == ORDER
        }

    def read_map(self, key):
        start = self.maps[key] + 1
        return {
            k: records(k, d) if k in FORMATS else d
            for k, d in zip(ORDER, self.data[start : start + 10])
        }

    def resources(self):
        walls = {}
        for key in ("TEXTURE1", "TEXTURE2"):
            if key in self.lumps:
                data = self.lumps[key]
                (n,) = struct.unpack_from("<i", data)
                for (pos,) in struct.iter_unpack("<i", data[4 : 4 + 4 * n]):
                    raw, w, h = struct.unpack_from("<8s4xhh", data, pos)
                    walls[name(raw)] = (w, h)
        return walls, set(self.names[self.names.index("F_START") + 1 : self.names.index("F_END")])


def raw_map(rows, reconstruction=None):
    data = bytearray(12)
    directory = bytearray()
    for key in ["E1M1", *ORDER]:
        lump = pack(key, rows[key]) if key in rows and key in FORMATS else rows.get(key, b"")
        directory.extend(DIRECTORY.pack(len(data), len(lump), key.encode()))
        data.extend(lump)
    if reconstruction is not None:
        directory.extend(DIRECTORY.pack(len(data), len(reconstruction), b"DLAB002"))
        data.extend(reconstruction)
    struct.pack_into("<4sii", data, 0, b"PWAD", len(directory) // DIRECTORY.size, len(data))
    return data + directory
