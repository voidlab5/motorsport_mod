"""Draws the shop's screens into pictures, without the game.

    python tools/render_screens.py <shop screens test .exe> <output folder> [<finishes folder>]

With a folder holding motorsport_finishes.png and finishes.txt
(tools/shop_swatches.py --colours), the paint pages show the title's own colours.

The program writes each screen as the list of quads the game would be given;
this puts them together. The title's own font exists only while it runs, so the
letters here are the loader kit's stand-in (Roboto): spacing and weight differ.
"""
import pathlib
import re
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
KIT = ROOT.parent / "bin" / "scripts" / "lib"
FACES = {"plain": 0, "bold": 1, "condensed": 2, "heavy": 3}


def write_atlas(to):
    """The kit's list of letters in the form the program reads."""
    text = (KIT / "ui_kit_font.luau").read_text(encoding="utf-8")
    size = [re.search(rf"\n    {k} = (\d+)", text)[1] for k in ("width", "height")]
    out = [f"atlas {size[0]} {size[1]}"]
    for face, px, top, cap, glyphs in re.findall(
            r'face = "(\w+)", size = (\d+),.*?cap_top = (\d+), cap = (\d+), glyphs = \{([^}]*)\}', text, re.S):
        out.append(f"font {FACES[face]} {px} {top} {cap}")
        n = [v for v in re.split(r"[,\s]+", glyphs) if v]
        letters = sorted((n[i:i + 7] for i in range(0, len(n), 7)), key=lambda g: int(g[0]))
        out += ["g " + " ".join(g) for g in letters]
    to.write_text("\n".join(out) + "\n", encoding="utf-8")


def backdrop(width):
    """A plain dark garage, so panels are seen against something."""
    y = np.linspace(0, 1, 1080)[:, None]
    x = np.linspace(-1, 1, width)[None, :]
    light = np.where(y < 0.68, 78 + 46 * y, 118 - 70 * (y - 0.68) / 0.32) * (1 - 0.42 * x * x)
    return np.stack([light * 0.96, light * 0.93, light], axis=2)


def put(canvas, sheet, q):
    x, y, w, h, turn, r, g, b, a, u0, v0, u1, v1 = q
    c, s = np.cos(turn), np.sin(turn)
    hx, hy = (abs(w * c) + abs(h * s)) / 2, (abs(w * s) + abs(h * c)) / 2
    left, right = max(0, int(np.floor(x - hx - 1))), min(canvas.shape[1], int(np.ceil(x + hx + 1)))
    top, foot = max(0, int(np.floor(y - hy - 1))), min(canvas.shape[0], int(np.ceil(y + hy + 1)))
    if left >= right or top >= foot:
        return
    px, py = np.meshgrid(np.arange(left, right) + 0.5 - x, np.arange(top, foot) + 0.5 - y)
    lx, ly = px * c + py * s, -px * s + py * c
    # Soft over one pixel at the edges.
    cover = np.clip(w / 2 - np.abs(lx) + 0.5, 0, 1) * np.clip(h / 2 - np.abs(ly) + 0.5, 0, 1)
    sh, sw = sheet.shape
    u = (u0 + (u1 - u0) * np.clip(lx / w + 0.5, 0, 1)) * sw - 0.5
    v = (v0 + (v1 - v0) * np.clip(ly / h + 0.5, 0, 1)) * sh - 0.5
    i, j = np.floor(u).astype(int), np.floor(v).astype(int)
    fu, fv = u - i, v - j
    at = lambda jj, ii: sheet[np.clip(jj, 0, sh - 1), np.clip(ii, 0, sw - 1)]
    alpha = (at(j, i) * (1 - fu) + at(j, i + 1) * fu) * (1 - fv) + (at(j + 1, i) * (1 - fu) + at(j + 1, i + 1) * fu) * fv
    alpha = (alpha / 255 * cover * a / 255)[:, :, None]
    part = canvas[top:foot, left:right]
    part[:] = part * (1 - alpha) + np.array([r, g, b]) * alpha


def main():
    program, folder = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2]).resolve()
    folder.mkdir(parents=True, exist_ok=True)
    write_atlas(folder / "atlas.txt")
    real = pathlib.Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else None
    extra = [ROOT / "research" / "shop" / "colours.csv", real / "finishes.txt"] if real else []
    subprocess.run([program, "--stills", folder / "atlas.txt", folder, *extra], check=True)
    alpha = lambda p: np.asarray(Image.open(p).convert("RGBA"))[:, :, 3].astype(float)
    sheets = [alpha(ROOT / "ui" / "motorsport_ui.png"), alpha(KIT / "ui_kit_atlas.png")]
    if real:
        sheets.append(alpha(real / "motorsport_finishes.png"))
    for path in sorted(folder.glob("*.quads")):
        lines = path.read_text().split("\n")
        width, count = lines[0].split()
        canvas = backdrop(int(float(width)))
        for line in lines[1:int(count) + 1]:
            n = line.split()
            put(canvas, sheets[int(n[0])], [float(v) for v in n[1:]])
        Image.fromarray(np.clip(canvas + 0.5, 0, 255).astype(np.uint8)).save(path.with_suffix(".png"))
        path.unlink()
        print(path.stem, count, "sprites")
    (folder / "atlas.txt").unlink()


main()
