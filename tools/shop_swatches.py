"""Makes the paint pages' swatches from the player's own game, on this PC.

    python tools/shop_swatches.py [--colours]

The game's menu draws a colour as a flat paint with a picture of its finish
blended over it (docs/SHOP_CODE.md, Swatches). The finishes' pictures are in
data/ttdb/ui/ttdb_ui.ttpf. Our menu can only tint pictures, so each is cut into
layers by brightness: drawn one over the other, each in the colour the game's
rule gives there, they make the game's swatch (src/swatches.hpp).

Writes bin/scripts/motorsport/motorsport_finishes.png and, beside the mod,
finishes.txt. Both hold the game's own art: neither belongs in this repository.
The table of finishes is read from the running game (read only). --colours also
writes its colours to research/shop/colours.csv, for tools/render_screens.py.
Needs cargo once, for tools/unbcpack.
"""
import bisect
import io
import json
import mmap
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib

import numpy as np
from PIL import Image

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from game_memory import Game  # noqa: E402

MOD = pathlib.Path(__file__).resolve().parents[1]
BIN = MOD.parent / "bin"
PICTURE = BIN / "scripts" / "motorsport" / "motorsport_finishes.png"
LIST = BIN / "plugins" / "larp-motorsport" / "finishes.txt"
COLOURS = MOD / "research" / "shop" / "colours.csv"
FINISH_SLOTS = (0x1B060A0C, 0x69916BD7)
# Parts whose tile is a shape in their colour: the exhaust flames.
SHAPE_SLOTS = (0x2A1B3FE0,)
COLOUR_SLOTS = (0x45080836, 0xE3BFB1AC, 0x7E462AEC, 0x58EBCB76, 0x1966440B, 0x9377C44B)
SWATCHES = 0x148D479F8
# The picture: small cells of 64, then wide ones of 256 x 76 (src/swatches.hpp).
WIDTH, HEIGHT, SMALL, WIDE, TALL, WIDE_TOP = 2048, 1024, 64, 256, 76, 192
BAND = 50


def tables(game):
    """The game's two tables: a swatch by item key, a finish by item key."""
    db = game.read(game.u64(game.va(SWATCHES)), 0x20)

    def table(at, stride):
        groups, first, out = struct.unpack_from("<I", db, at)[0], struct.unpack_from("<Q", db, at + 8)[0], {}
        for g in range(groups):
            size = 0x10 + 16 * stride
            raw = game.read(first + g * size, size)
            for i in range(16):
                if not raw[i] & 0x80:
                    here = 0x10 + i * stride
                    out[struct.unpack_from("<I", raw, here)[0]] = raw[here + 8:here + stride]
        return out

    colours = {k: struct.unpack_from("<II", v) for k, v in table(0, 0x28).items()}
    finishes = {k: struct.unpack_from("<QIff", v) for k, v in table(16, 0x20).items()}
    return colours, finishes


def shapes(game, keys):
    """The pictures that the swatch presets of these keys draw their colour as."""
    db = game.read(game.u64(game.va(SWATCHES)), 0x20)
    groups, first, found = struct.unpack_from("<I", db, 0)[0], struct.unpack_from("<Q", db, 8)[0], set()
    for g in range(groups):
        raw = game.read(first + g * (0x10 + 16 * 0x28), 0x10 + 16 * 0x28)
        for i in range(16):
            here = 0x10 + i * 0x28
            if raw[i] & 0x80 or struct.unpack_from("<I", raw, here)[0] not in keys:
                continue
            preset = struct.unpack_from("<Q", raw, here + 0x18)[0]
            held = game.read(preset, 0x28) if preset else None
            if held and struct.unpack_from("<Q", held, 0x20)[0]:
                found.add(struct.unpack_from("<Q", held, 0x20)[0])
    return found


def parts(game):
    """item -> (slot, key, category) of the title's parts in the slots asked for."""
    heap, head = game.u64(game.va(0x14AB83EC0)), game.u64(game.va(0x14AB83EB8))
    count, out = game.u32(head + 0x14), {}
    for offset in struct.unpack(f"<{count}I", game.read(game.u64(head + 0x18), count * 4)):
        record = game.read(heap + offset, 0x24) if offset else None
        if not record or record[0x19] != 1:
            continue
        meta = game.read(struct.unpack_from("<Q", record, 0x10)[0], 0x1C)
        if meta:
            slot, key, _, category = struct.unpack_from("<IIII", meta, 0x0C)
            if slot in FINISH_SLOTS + COLOUR_SLOTS + SHAPE_SLOTS:
                out[struct.unpack_from("<I", record, 0x20)[0]] = (slot, key, category)
    return out


class Pictures:
    """The interface's pictures by their 64-bit number: one-channel ones of 256."""

    # Which bit of a block's column (0) or row (1) each bit of its place is.
    PLACE = [(0, 0), (1, 0), (1, 1), (0, 1), (0, 2), (1, 2), (0, 3), (1, 3), (0, 4)]

    def __init__(self, folder):
        self.path = folder / "data" / "ttdb" / "ui" / "ttdb_ui.ttpf"
        self.packing = folder / "bcpack-tables.bin"
        with self.path.open("rb") as f:
            self.m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        self.numbers, self.records = self._index()
        chunks = [struct.unpack_from("<II", self.m, at) for at in range(0x20, self.records - 64, 8)]
        # Where each chunk is, by the 16 KB block of the unpacked file it begins in.
        self.chunks = [(b & 0xFFFFF, (a & 0x3FFFFF) * 256) for a, b in chunks]

    def _index(self):
        """The sorted list of numbers, with a 16-byte record for each before it."""
        words = np.frombuffer(self.m[:0x100000], "<u8")
        rising = np.concatenate(([False], words[1:] > words[:-1]))
        best, start = (0, 0), 0
        for i in range(1, len(words) + 1):
            if i == len(words) or not rising[i]:
                best, start = max(best, (i - start, start)), i
        count, first = best
        if count < 1000:
            raise RuntimeError("the picture file is not laid out as expected")
        return {int(n): i for i, n in enumerate(words[first:first + count])}, first * 8 - 16 * count

    def place(self, number):
        """(offset, packed size) of the full picture, the 32 KB after its 8 KB half-size copy."""
        first = (struct.unpack_from("<I", self.m, self.records + 16 * self.numbers[number])[0] & 0xFFFFF) // 4
        at = bisect.bisect_left(self.chunks, (first, 0))
        for i in range(at + 1, at + 6):
            # The half-size copy is half a block long and the full picture two.
            before, here, after = (self.chunks[i + k][0] for k in (-1, 0, 1))
            if here - before <= 1 and after - here == 2:
                return self.chunks[i][1], self.chunks[i + 1][1] - self.chunks[i][1]
        raise RuntimeError(f"picture {number:016x} is not packed as expected")

    def blocks(self, number, unpack):
        offset, packed = self.place(number)
        try:
            raw = zlib.decompressobj().decompress(self.m[offset:offset + packed])
        except zlib.error:
            raw = unpack(self.path, self.packing, offset, packed, 32768)
        if len(raw) != 32768:
            raise RuntimeError(f"picture {number:016x} is {len(raw)} bytes")
        return raw

    def picture(self, number, unpack):
        raw, out = self.blocks(number, unpack), np.zeros((256, 256))
        for row in range(64):
            for column in range(64):
                at = sum(((row if down else column) >> bit & 1) << k for k, (down, bit) in enumerate(self.PLACE))
                block = raw[((row // 16) * 2 + column // 32) * 4096 + at * 8:][:8]
                a, b = block[0], block[1]
                shades = [a, b] + ([((7 - k) * a + k * b) / 7 for k in range(1, 7)] if a > b else
                                   [((5 - k) * a + k * b) / 5 for k in range(1, 5)] + [0, 255])
                bits = int.from_bytes(block[2:], "little")
                out[row * 4:row * 4 + 4, column * 4:column * 4 + 4] = \
                    np.array([shades[bits >> 3 * k & 7] for k in range(16)]).reshape(4, 4)
        return out / 255


def shape(pictures, number, unpack):
    """A shape's picture as the game draws it: the alpha of a BC7 one of 256, 0 to 1."""
    first = (struct.unpack_from("<I", pictures.m, pictures.records + 16 * pictures.numbers[number])[0] & 0xFFFFF) // 4
    at = bisect.bisect_left(pictures.chunks, (first, 0))
    for i in range(at, at + 8):
        # The full picture is four blocks of 16 KB.
        (here, offset), (after, end) = pictures.chunks[i], pictures.chunks[i + 1]
        if after - here != 4:
            continue
        try:
            raw = zlib.decompressobj().decompress(pictures.m[offset:end])
        except zlib.error:
            raw = unpack(pictures.path, pictures.packing, offset, end - offset, 65536, 7)
        if len(raw) == 65536:
            break
    else:
        raise RuntimeError(f"shape {number:016x} is not packed as expected")
    # Blocks of 16 bytes: 16 by 16 of them to 4 KB, those pages row by row. The
    # 4096 blocks are decoded as one column, then put in their places.
    header = (b"DDS " + struct.pack("<7I", 124, 0x1007, 4 * 4096, 4, len(raw), 0, 0) + b"\0" * 44 +
              struct.pack("<2I4s5I", 32, 4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0) +
              struct.pack("<5I", 98, 3, 0, 1, 0))
    tiles = np.array(Image.open(io.BytesIO(header + raw)).convert("RGBA"))[..., 3].reshape(4096, 4, 4)
    out = np.zeros((256, 256))
    for k in range(4096):
        down = (k & 1) | (k >> 1 & 1) << 1 | (k >> 4 & 1) << 2 | (k >> 6 & 1) << 3
        across = (k >> 2 & 1) | (k >> 3 & 1) << 1 | (k >> 5 & 1) << 2 | (k >> 7 & 1) << 3
        row, column = (k >> 8) // 4 * 16 + down, (k >> 8) % 4 * 16 + across
        out[row * 4:row * 4 + 4, column * 4:column * 4 + 4] = tiles[k]
    return out / 255


def unpacker():
    program = MOD / "build" / "unbcpack" / "release" / "unbcpack.exe"
    if not program.exists():
        subprocess.run(["cargo", "build", "--release", "--quiet", "--manifest-path", str(MOD / "tools" / "unbcpack" / "Cargo.toml"),
                        "--target-dir", str(MOD / "build" / "unbcpack")], check=True)

    def unpack(path, packing, offset, packed, size, format=4):
        with tempfile.TemporaryDirectory() as folder:
            out = pathlib.Path(folder) / "blocks"
            subprocess.run([str(program), str(packing), str(path), str(format)], input=f"{offset} {packed} {size} {out}\n", text=True, check=True)
            return out.read_bytes()
    return unpack


def cuts(picture, layers):
    """The brightnesses to cut at: closer together where more of the picture is."""
    low, high = picture.min(), picture.max()
    even, much = np.linspace(low, high, layers + 1), np.quantile(picture, np.linspace(0, 1, layers + 1))
    return (even + much) / 2


def names():
    found = MOD / "research" / "shop" / "scripts" / "names.json"
    return json.loads(found.read_text(encoding="utf-8"))["parts"] if found.exists() else {}


def main():
    game = Game()
    colours, finishes = tables(game)
    items = parts(game)
    folder = pathlib.Path((MOD.parent / "game-dir.txt").read_text(encoding="utf-8-sig").strip())
    pictures, unpack = Pictures(folder), unpacker()
    wanted = {}
    for slot, key, _ in items.values():
        if slot in FINISH_SLOTS and key in finishes and finishes[key][0]:
            number, mode, _, _ = finishes[key]
            # Those whose colour turns with the light bend more between two cuts.
            wanted[number] = max(wanted.get(number, 0), 8 if mode >= 5 else 3)
    drawn = shapes(game, [key for slot, key, _ in items.values() if slot in SHAPE_SLOTS])
    for number in drawn:
        wanted[number] = 1
    sheet, lines, cell = np.zeros((HEIGHT, WIDTH), np.uint8), ["motorsport-finishes-v1"], 0
    for number, layers in sorted(wanted.items()):
        full = shape(pictures, number, unpack) if number in drawn else pictures.picture(number, unpack)
        small = full.reshape(SMALL, 256 // SMALL, SMALL, 256 // SMALL).mean((1, 3))
        at = (0.0, 1.0) if number in drawn else cuts(full, layers)
        lines.append(f"{number:016x} {cell} " + " ".join(f"{t:.5f}" for t in at))
        for low, high in zip(at, at[1:]):
            for picture, x, y in ((small, cell % (WIDTH // SMALL) * SMALL, cell // (WIDTH // SMALL) * SMALL),
                                  (full[BAND:BAND + TALL], cell % (WIDTH // WIDE) * WIDE, WIDE_TOP + cell // (WIDTH // WIDE) * TALL)):
                part = np.clip((picture - low) / max(high - low, 1e-6), 0, 1)
                sheet[y:y + part.shape[0], x:x + part.shape[1]] = np.round(part * 255)
            cell += 1
    if cell > WIDTH // SMALL * (WIDE_TOP // SMALL) or WIDE_TOP + -(-cell // (WIDTH // WIDE)) * TALL > HEIGHT:
        raise RuntimeError(f"{cell} layers do not fit the picture")
    PICTURE.parent.mkdir(parents=True, exist_ok=True)
    white = np.full_like(sheet, 255)
    Image.fromarray(np.dstack([white, white, white, sheet])).save(PICTURE)
    LIST.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    print(f"{len(wanted)} finishes in {cell} layers: {PICTURE}, {LIST}")
    if "--colours" in sys.argv:
        called, out = names(), ["slot,item,key,category,name,price,tint,second,finish,mode,strength,film"]
        for item, (slot, key, category) in sorted(items.items()):
            about, finish = called.get(f"{item:08x}", {}), finishes.get(key, (0, 0, 0, 0))
            tint, second = colours.get(key, (0, 0))
            if about.get("name") or slot == 0x1966440B:
                out.append(f"{slot:08x},{item:08x},{key:08x},{category:08x},{about.get('name', '')},{about.get('buy') or 0},{tint:08x},{second:08x},"
                           f"{finish[0]:016x},{finish[1]},{finish[2]:.4f},{finish[3]:.4f}")
        COLOURS.write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
        print(f"{len(out) - 1} colours and finishes: {COLOURS}")


if __name__ == "__main__":
    main()
