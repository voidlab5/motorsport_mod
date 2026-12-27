"""Packs ui/icons/*.svg into the shop's picture and lists where each one is.

    python tools/make_icons.py [--preview sheet.png]

Writes ui/motorsport_ui.png (2048 x 1024, white on clear) and src/ui_sheet.hpp.
Each icon is in it twice, for tiles and for rows: the title shrinks a picture
without smoothing it, so a large one drawn small would lose its thin lines.
Draws the few kinds of SVG the icons use: path, circle and rect with a stroke
and a fill. Black takes away what is under it.
"""
import argparse
import math
import pathlib
import re
import xml.etree.ElementTree as ET

from PIL import Image, ImageChops, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parent.parent
WIDTH, HEIGHT, CELL, LARGE, FINE = 2048, 1024, 64, 128, 16


def arc(x0, y0, rx, ry, turn, large, sweep, x1, y1):
    """An SVG arc as points (the standard's end point to centre conversion)."""
    if (x0, y0) == (x1, y1) or not rx or not ry:
        return [(x1, y1)]
    rx, ry, phi = abs(rx), abs(ry), math.radians(turn)
    c, s = math.cos(phi), math.sin(phi)
    dx, dy = (x0 - x1) / 2, (y0 - y1) / 2
    px, py = c * dx + s * dy, -s * dx + c * dy
    grow = px * px / (rx * rx) + py * py / (ry * ry)
    if grow > 1:
        rx, ry = rx * math.sqrt(grow), ry * math.sqrt(grow)
    top = rx * rx * ry * ry - rx * rx * py * py - ry * ry * px * px
    k = math.sqrt(max(0.0, top / (rx * rx * py * py + ry * ry * px * px)))
    if bool(large) == bool(sweep):
        k = -k
    qx, qy = k * rx * py / ry, -k * ry * px / rx
    cx, cy = c * qx - s * qy + (x0 + x1) / 2, s * qx + c * qy + (y0 + y1) / 2
    a0 = math.atan2((py - qy) / ry, (px - qx) / rx)
    span = math.atan2((-py - qy) / ry, (-px - qx) / rx) - a0
    if sweep and span < 0:
        span += 2 * math.pi
    if not sweep and span > 0:
        span -= 2 * math.pi
    steps = max(4, int(abs(span) * max(rx, ry)))
    out = []
    for i in range(1, steps + 1):
        a = a0 + span * i / steps
        ex, ey = rx * math.cos(a), ry * math.sin(a)
        out.append((c * ex - s * ey + cx, s * ex + c * ey + cy))
    return out


def path_lines(d):
    """[(points, closed)] of a path with absolute M L H V C A Z."""
    tokens = re.findall(r"[A-Za-z]|-?\d*\.?\d+", d)
    lines, at, i, verb = [], (0.0, 0.0), 0, ""

    def take(n):
        nonlocal i
        got = [float(t) for t in tokens[i:i + n]]
        i += n
        return got

    while i < len(tokens):
        if tokens[i].isalpha():
            verb = tokens[i]
            i += 1
        if verb == "Z":
            lines[-1] = (lines[-1][0], True)
            continue
        if verb == "M":
            at = tuple(take(2))
            lines.append(([at], False))
            verb = "L"
            continue
        points = lines[-1][0]
        if verb == "L":
            points.append(tuple(take(2)))
        elif verb == "H":
            points.append((take(1)[0], at[1]))
        elif verb == "V":
            points.append((at[0], take(1)[0]))
        elif verb == "C":
            x1, y1, x2, y2, x3, y3 = take(6)
            for k in range(1, 25):
                t = k / 24
                u = 1 - t
                points.append((u ** 3 * at[0] + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t ** 3 * x3,
                               u ** 3 * at[1] + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t ** 3 * y3))
        elif verb == "A":
            points.extend(arc(*at, *take(7)))
        else:
            raise ValueError(f"path command {verb!r} is not drawn here")
        at = points[-1]
    return lines


def shape_lines(node):
    tag = node.tag.split("}")[-1]
    n = {k: float(v) for k, v in node.attrib.items() if k in ("cx", "cy", "r", "x", "y", "width", "height", "rx")}
    if tag == "path":
        return path_lines(node.attrib["d"])
    if tag == "circle":
        ring = [(n["cx"] + n["r"] * math.cos(a * math.pi / 48), n["cy"] + n["r"] * math.sin(a * math.pi / 48))
                for a in range(96)]
        return [(ring, True)]
    if tag == "rect":
        x, y, w, h, r = n["x"], n["y"], n["width"], n["height"], n.get("rx", 0.0)
        if not r:
            return [([(x, y), (x + w, y), (x + w, y + h), (x, y + h)], True)]
        return path_lines(f"M{x + r} {y}H{x + w - r}A{r} {r} 0 0 1 {x + w} {y + r}V{y + h - r}"
                          f"A{r} {r} 0 0 1 {x + w - r} {y + h}H{x + r}A{r} {r} 0 0 1 {x} {y + h - r}"
                          f"V{y + r}A{r} {r} 0 0 1 {x + r} {y}Z")
    raise ValueError(f"<{tag}> is not drawn here")


def stroke(mask, points, closed, width, round_ends, value):
    draw = ImageDraw.Draw(mask)
    half = width * FINE / 2
    at = [(x * FINE, y * FINE) for x, y in points]
    pairs = list(zip(at, at[1:] + ([at[0]] if closed else [])))
    for (x0, y0), (x1, y1) in pairs:
        length = math.hypot(x1 - x0, y1 - y0)
        if length:
            nx, ny = -(y1 - y0) / length * half, (x1 - x0) / length * half
            draw.polygon([(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)], fill=value)
    joints = at if closed or round_ends else at[1:-1]
    for x, y in joints:
        draw.ellipse((x - half, y - half, x + half, y + half), fill=value)


def draw_svg(path, size=CELL):
    root = ET.parse(path).getroot()
    if root.attrib.get("viewBox") != "0 0 64 64":
        raise ValueError(f"{path.name}: the view box must be 0 0 64 64")
    mask = Image.new("L", (CELL * FINE, CELL * FINE))

    def walk(node, style):
        style = {**style, **{k: v for k, v in node.attrib.items() if k in ("fill", "stroke", "stroke-width", "stroke-linecap")}}
        if len(node):
            for child in node:
                walk(child, style)
            return
        for points, closed in shape_lines(node):
            if style["fill"] != "none":
                ImageDraw.Draw(mask).polygon([(x * FINE, y * FINE) for x, y in points],
                                             fill=0 if style["fill"] == "black" else 255)
            if style["stroke"] != "none":
                stroke(mask, points, closed, float(style["stroke-width"]), style["stroke-linecap"] == "round",
                       0 if style["stroke"] == "black" else 255)

    walk(root, {"fill": "none", "stroke": "white", "stroke-width": "4", "stroke-linecap": "round"})
    return mask.resize((size, size), Image.BOX)


def glow(size):
    """A soft round shade to set the dashboard off from a bright road."""
    fine = Image.new("L", (size, size))
    for y in range(size):
        for x in range(size):
            d = math.hypot(x + 0.5 - size / 2, y + 0.5 - size / 2) / (size / 2)
            t = max(0.0, min(1.0, (1.0 - d) / 0.55))
            fine.putpixel((x, y), round(255 * t * t * (3 - 2 * t)))
    return fine


def plain_shapes():
    """The pieces panels are made of: (name, picture, how far in to cut it)."""
    big = 32
    slant = Image.new("L", (8 * big, 64 * big // 4))
    w, h = slant.size
    ImageDraw.Draw(slant).polygon([(w, 0), (w, h), (0, h)], fill=255)
    left = slant.resize((8, 64), Image.BOX)
    circle = Image.new("L", (64 * 8, 64 * 8))
    ImageDraw.Draw(circle).ellipse((8, 8, 64 * 8 - 9, 64 * 8 - 9), fill=255)
    fade = Image.new("L", (64, 8))
    for x in range(64):
        fade.paste(255 - round(255 * x / 63), (x, 0, x + 1, 8))
    return [("white", Image.new("L", (8, 8), 255), 2.0), ("slant_left", left, 0.0),
            ("slant_right", ImageChops.invert(left), 0.0), ("circle", circle.resize((64, 64), Image.BOX), 0.5),
            ("fade_right", fade, 0.5)]


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--preview", type=pathlib.Path)
    args = args.parse_args()
    alpha = Image.new("L", (WIDTH, HEIGHT))
    cells = []
    icons = sorted((ROOT / "ui" / "icons").glob("*.svg"))
    # The dashboard's: warning lamps at both sizes, its numerals only large.
    lamps = sorted(p for p in (ROOT / "ui" / "hud").glob("*.svg") if not p.stem.startswith("num_"))
    numerals = sorted((ROOT / "ui" / "hud").glob("num_*.svg"))
    icons += lamps
    top = 0
    large = [(p.stem + "+", draw_svg(p, LARGE), 0.5) for p in icons] + \
        [(p.stem, draw_svg(p, LARGE), 0.5) for p in numerals] + [("glow", glow(LARGE), 0.5)]
    for size, pieces in ((LARGE, large),
                         (CELL, plain_shapes() + [(p.stem, draw_svg(p), 0.5) for p in icons])):
        across = WIDTH // size
        for i, (name, picture, inset) in enumerate(pieces):
            x, y = i % across * size, top + i // across * size
            if y + size > HEIGHT:
                raise SystemExit("The picture is full.")
            alpha.paste(picture, (x, y))
            cells.append((name, x, y, *picture.size, inset))
        top += (len(pieces) + across - 1) // across * size
    white = Image.new("L", alpha.size, 255)
    Image.merge("RGBA", (white, white, white, alpha)).save(ROOT / "ui" / "motorsport_ui.png", optimize=True)
    lines = "\n".join(f'    {{"{n}",{x},{y},{w},{h},{i}f}},' for n, x, y, w, h, i in sorted(cells))
    (ROOT / "src" / "ui_sheet.hpp").write_text(f"""#pragma once
// Where each piece is in ui/motorsport_ui.png. Written by tools/make_icons.py.
#include <algorithm>
#include <array>
#include <string_view>

namespace motorsport::ui {{
inline constexpr float sheet_width={WIDTH}.f,sheet_height={HEIGHT}.f;
// The picture's file and the name it is loaded under.
inline constexpr const char *sheet_file="motorsport/motorsport_ui.png",*sheet_name="motorsport_ui";
struct Cell {{std::string_view name;float x,y,w,h,inset;}};
// Sorted by name.
inline constexpr std::array<Cell,{len(cells)}> sheet_cells{{{{
{lines}
}}}};
inline const Cell* find_cell(std::string_view name) noexcept {{
    const auto at=std::lower_bound(sheet_cells.begin(),sheet_cells.end(),name,[](const Cell& c,std::string_view n){{return c.name<n;}});
    return at!=sheet_cells.end()&&at->name==name?&*at:nullptr;
}}
}}
""", encoding="utf-8", newline="\n")
    print(f"{len(cells)} pieces")
    if args.preview:
        across, wide, high = 8, 190, 176
        board = Image.new("RGB", (across * wide, (len(icons) + across - 1) // across * high), (32, 32, 44))
        draw = ImageDraw.Draw(board)
        for i, path in enumerate(icons):
            x, y = i % across * wide, i // across * high
            board.paste((249, 249, 249), (x + 16, y + 18), draw_svg(path, 104))
            # As the pages show it.
            board.paste((249, 249, 249), (x + 136, y + 54), draw_svg(path).resize((32, 32), Image.BOX))
            draw.text((x + 16, y + 136), path.stem, fill=(150, 150, 165))
        board.save(args.preview)


main()
