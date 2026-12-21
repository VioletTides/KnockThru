#!/usr/bin/env python3
"""Builds the KnockThru logo from the controller sprites.

Usage: python3 scripts/logo.py

Run it after scripts/trace_sprites.py. It reads the controller outlines in
src/sprite_shapes.hpp, so the logo has the same outlines as the knock animations.
Two controllers knock heads, each turned 22 degrees, with three rays above them.
The cel shading comes from cel() in scripts/cad_sprites.py, lit from the upper left.

Writes:
  src/logo_shapes.hpp         the polygons Panel::draw_icon draws, in two versions
  images/logo.svg             the square tile
  images/logo-wordmark.svg    the mark and the name, at the top of the README
  images/logo-wordmark-santa.svg   the same with the Santa hat from scripts/hat_shapes.py
  images/social-preview.png   the 1280 by 640 GitHub social preview

The README shows the hat wordmark from December 20 to January 1, the same days the
app puts the hat on its own logo. .github/workflows/readme-logo.yml picks the file.

The same inputs give the same files. Needs numpy, opencv-python, fontTools, Pillow,
and rsvg-convert.
"""
import io
import re
import subprocess
import sys
from pathlib import Path

import cv2
import numpy as np
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import cad_sprites as cs  # noqa: E402
import hat_shapes  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
GRID = 64  # the logo spans 64 by 64 units
N = 2048  # raster size for the masks, in pixels
K = N / GRID  # pixels per unit
EPSILON = 1.0  # outline tolerance, in raster pixels

# Placement. Each head centre sits 12.68 units from the middle, 11.63 units in radius,
# with the controller turned 22 degrees so the heads lean in.
HEAD_Y, HEAD_OFFSET, HEAD_RADIUS, TILT = 29.4, 12.68, 11.63, 22.0
SPRITE_HEAD_RADIUS = 0.2964  # in sprite heights, as head_radius() in src/panel_calibration.cpp
RAYS = (((23.04, 14.72), (20.39, 10.48)), ((32.0, 14.26), (32.0, 9.26)), ((40.96, 14.72), (43.61, 10.48)))
RAY_WIDTH = 2.4
# The bar icon draws at 38 px, about one unit per pixel. Its outlines shrink by this many
# units, and the ring around each stick grows by the same, so the gaps stay open. The
# face buttons keep their size.
BAR_SHRINK = 0.9

COLORS = {  # as in src/panel_style.hpp
    "Text": cs.INK, "Shade": cs.SHADE, "Highlight": cs.HIGHLIGHT, "Accent": cs.ACCENT,
    "AccentShade": cs.SHADE_ACCENT,
}
FILLS = tuple(COLORS)  # draw order
BACKGROUND = (18, 20, 24)  # kBackground
DIM = (150, 156, 168)  # kDim
FONT = ROOT / "assets" / "fonts" / "NotoSans-SemiBold.ttf"
HAT_RED = (216, 52, 63)  # kHatRed in src/panel.cpp
# The mark spans x 7.3 to 56.7. The hat reaches left to x 1.9, so the hat wordmark starts the
# mark at x 1.6 instead, as Panel::draw_icon does.
MARK_LEFT, HAT_LEFT = 7.3, 1.6


def num(v):
    """A number for an SVG attribute, to 2 decimals without trailing zeros."""
    return f"{v:.2f}".rstrip("0").rstrip(".")


def hex_color(rgb):
    return "#" + "".join(f"{v:02x}" for v in rgb)


def sprite_rings(name, group):
    """The rings of one group ("body" or "accent") of a sprite in src/sprite_shapes.hpp."""
    text = (ROOT / "src" / "sprite_shapes.hpp").read_text()
    block = text[text.index(f"inline const Sprite {name}{{"):]
    block = block[block.index(f"// {group}\n"):]
    block = block[:block.index("\n    },\n")]
    return [np.array([float(v.rstrip("f")) for v in ring.split(", ")]).reshape(-1, 2)
            for ring in re.findall(r"\{([-0-9., f]+)\}", block)]


def place(rings, center, degrees):
    """Moves sprite rings, 1 unit tall with the head centre at 0, 0, into logo units. The
    sprite turns clockwise on screen by `degrees`."""
    a = np.radians(degrees)
    turn = np.array([[np.cos(a), -np.sin(a)], [np.sin(a), np.cos(a)]])
    scale = HEAD_RADIUS / SPRITE_HEAD_RADIUS
    return [ring * scale @ turn.T + center for ring in rings]


def capsule(a, b, radius, steps=16):
    """A ray: a line from a to b with round ends, as one ring."""
    a, b = np.array(a), np.array(b)
    d = b - a
    base = np.arctan2(d[1], d[0])
    ends = []
    for end, start in ((b, base - np.pi / 2), (a, base + np.pi / 2)):
        t = start + np.linspace(0, np.pi, steps)
        ends.append(end + radius * np.stack([np.cos(t), np.sin(t)], -1))
    return np.vstack(ends)


def raster(rings):
    """Fills rings with the even-odd rule into an N by N mask."""
    mask = np.zeros((N, N), bool)
    for ring in rings:
        one = np.zeros((N, N), np.uint8)
        cv2.fillPoly(one, [np.round(ring * K * 16).astype(np.int32)], 1, cv2.LINE_8, shift=4)
        mask ^= one.astype(bool)
    return mask


def controllers():
    """Each controller's body and stick masks, left then right."""
    out = []
    for name, side in (("kControllerLeft", -1), ("kControllerRight", 1)):
        center = np.array([GRID / 2 + side * HEAD_OFFSET, HEAD_Y])
        degrees = -side * TILT
        out.append((raster(place(sprite_rings(name, "body"), center, degrees)),
                    raster(place(sprite_rings(name, "accent"), center, degrees))))
    return out


def shrink_for_bar(body, stick):
    """Shrinks each part's outline and widens the stick's ring, keeping the face buttons."""
    d = cs.disk(2 * round(BAR_SHRINK * K) + 1)
    out = np.zeros(body.shape, bool)
    for part in cs.parts(body):
        solid = cs.filled(part)
        holes = solid & ~part
        count, labels = cv2.connectedComponents(holes.astype(np.uint8))
        well = np.zeros(body.shape, bool)
        for i in range(1, count):
            if (stick & (labels == i)).any():
                well |= labels == i
        shrunk = cv2.erode(solid.astype(np.uint8), d).astype(bool)
        out |= shrunk & ~(holes & ~well) & ~cv2.dilate(well.astype(np.uint8), d).astype(bool)
    return out


def layers(pairs, rays):
    """The five fills of the mark as masks, with cel shading on each controller."""
    out = {fill: np.zeros((N, N), bool) for fill in FILLS}
    for body, stick in pairs:
        shade, light, stick_shade = cs.cel(body, stick, 0)
        out["Text"] |= body
        out["Shade"] |= body & shade
        out["Highlight"] |= body & light
        out["Accent"] |= stick
        out["AccentShade"] |= stick & stick_shade
    out["Accent"] |= rays
    return out


def trace(mask):
    """The outlines of a mask in logo units. Rings use the even-odd rule."""
    contours, _ = cv2.findContours(mask.astype(np.uint8), cv2.RETR_LIST, cv2.CHAIN_APPROX_NONE)
    rings = []
    for contour in contours:
        if cv2.contourArea(contour) < 4:
            continue
        points = cv2.approxPolyDP(contour, EPSILON, True).reshape(-1, 2)
        if len(points) >= 3:
            rings.append([(round((x + 0.5) / K, 2), round((y + 0.5) / K, 2)) for x, y in points])
    return rings


def build(bar):
    pairs = controllers()
    if bar:
        pairs = [(shrink_for_bar(body, stick), stick) for body, stick in pairs]
    rays = raster([capsule(a, b, RAY_WIDTH / 2) for a, b in RAYS])
    return {fill: trace(mask) for fill, mask in layers(pairs, rays).items()}


def emit(shapes, indent=""):
    lines, sizes, points, first = [], [], [], 0
    for fill in FILLS:
        rings = shapes[fill]
        lines.append(f"{indent}    {{Fill::{fill}, {first}, {len(rings)}}},")
        first += len(rings)
        for ring in rings:
            sizes.append(len(ring))
            points += [v for point in ring for v in point]
    values = [f"{v:.2f}f" for v in points]
    rows = [", ".join(values[i:i + 16]) for i in range(0, len(values), 16)]
    return "\n".join([
        f"{indent}inline constexpr Shape kShapes[] = {{", *lines, f"{indent}}};", "",
        f"{indent}// Point count of each ring. Rings use the even-odd rule, so holes need no winding order.",
        f"{indent}inline constexpr int kRingSizes[] = {{{', '.join(map(str, sizes))}}};", "",
        f"{indent}// x, y pairs for all rings in order.",
        f"{indent}inline constexpr float kPoints[] = {{",
        *[f"{indent}    {row}," for row in rows], f"{indent}}};",
    ])


def write_header(tile, bar):
    (ROOT / "src" / "logo_shapes.hpp").write_text(
        "#pragma once\n\n"
        "// The KnockThru logo as filled polygons on a 64 by 64 grid, drawn by Panel::draw_icon.\n"
        "// Generated by scripts/logo.py from the controller outlines in sprite_shapes.hpp.\n"
        "// See THIRD_PARTY_NOTICES.md for the license of these outlines.\n\n"
        "namespace knockthru::logo {\n\n"
        "// Shade, Highlight, and AccentShade are the cel shading, drawn over the Text and Accent fills.\n"
        f"enum class Fill {{ {', '.join(FILLS)} }};\n\n"
        "struct Shape {\n    Fill fill;\n    int first_ring, ring_count;\n};\n\n"
        + emit(tile) + "\n\n"
        "// The dashboard bar's 38 px icon. Its outlines shrink and its stick rings grow, so the\n"
        "// gaps stay open at about one unit per pixel.\n"
        "namespace bar {\n\n" + emit(bar) + "\n\n} // namespace bar\n\n} // namespace knockthru::logo\n")


def mark_paths(shapes):
    out = []
    for fill in FILLS:
        if shapes[fill]:
            d = "".join("M" + "L".join(f"{x:.2f} {y:.2f}" for x, y in ring) + "Z" for ring in shapes[fill])
            out.append(f'<path fill="{hex_color(COLORS[fill])}" fill-rule="evenodd" d="{d}"/>')
    return "".join(out)


def hat_paths():
    """The Santa hat over the mark. Each gap takes the background colour."""
    colors = {"Red": HAT_RED, "White": cs.INK, "Gap": BACKGROUND}
    return "".join(
        f'<path fill="{hex_color(colors[fill])}" d="M' + "L".join(f"{x:.2f} {y:.2f}" for x, y in ring) + 'Z"/>'
        for fill, ring in hat_shapes.placed())


def text_path(text, size, x, baseline):
    """Text in Noto Sans SemiBold as one SVG path, starting at x."""
    font = TTFont(FONT)
    glyphs, cmap = font.getGlyphSet(), font.getBestCmap()
    scale = size / font["head"].unitsPerEm
    pen = SVGPathPen(glyphs, ntos=lambda v: f"{v:.2f}")
    for ch in text:
        name = cmap[ord(ch)]
        glyphs[name].draw(TransformPen(pen, (scale, 0, 0, -scale, x, baseline)))
        x += font["hmtx"][name][0] * scale
    return pen.getCommands(), x


def text_width(text, size):
    return text_path(text, size, 0, 0)[1]


def write_wordmark(shapes, santa):
    """The mark and the name, with or without the Santa hat. The hat reaches further left
    than the mark, so the hat version starts the mark at HAT_LEFT. The mark and name then
    move right by half the extra width, so the pair stays centred."""
    mark = mark_paths(shapes) + (hat_paths() if santa else "")
    left = HAT_LEFT if santa else MARK_LEFT
    extra = MARK_LEFT - left
    unit = 120 / 49.4  # wordmark pixels per logo unit
    dx = extra * unit / 2
    name, _ = text_path("KnockThru", 72, 206.68 + dx, 125.92)
    (ROOT / "images" / ("logo-wordmark-santa.svg" if santa else "logo-wordmark.svg")).write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 640 200" width="640" height="200">'
        f'<title>KnockThru</title><rect width="640" height="200" rx="24" fill="{hex_color(BACKGROUND)}"/>'
        f'<svg x="{num(60.28 - extra * unit + dx)}" y="40.00" width="{num((49.4 + extra) * unit)}" height="120" '
        f'viewBox="{num(left)} 7.4 {num(49.4 + extra)} 49.4">{mark}</svg>'
        f'<path d="{name}" fill="{hex_color(cs.INK)}"/></svg>\n')


def write_svgs(shapes):
    mark = mark_paths(shapes)
    bg = hex_color(BACKGROUND)
    (ROOT / "images" / "logo.svg").write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64">'
        f'<rect width="64" height="64" rx="14" fill="{bg}"/>{mark}</svg>\n')
    write_wordmark(shapes, False)
    write_wordmark(shapes, True)
    tagline = "Knock twice to toggle Steam Frame passthrough"
    title, _ = text_path("KnockThru", 134, 439.5, 343)
    line, _ = text_path(tagline, 36.75, 640 - text_width(tagline, 36.75) / 2, 479)
    social = (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 640" width="1280" height="640">'
        f'<rect width="1280" height="640" fill="{bg}"/>'
        f'<g transform="translate(101.8 134.3) scale(4.93)">{mark}</g>'
        f'<path d="{title}" fill="{hex_color(cs.INK)}"/><path d="{line}" fill="{hex_color(DIM)}"/></svg>')
    png = subprocess.run(["rsvg-convert", "-f", "png"], input=social.encode(), capture_output=True, check=True)
    Image.open(io.BytesIO(png.stdout)).convert("RGB").save(ROOT / "images" / "social-preview.png", optimize=True)


def main():
    if len(sys.argv) != 1:
        raise SystemExit(__doc__)
    tile, bar = build(False), build(True)
    write_header(tile, bar)
    write_svgs(tile)
    for label, shapes in (("tile", tile), ("bar", bar)):
        print(f"{label}: " + ", ".join(f"{fill} {sum(len(r) for r in shapes[fill])} points" for fill in FILLS))
    print("Wrote src/logo_shapes.hpp, images/logo.svg, images/logo-wordmark.svg, images/logo-wordmark-santa.svg,"
          " images/social-preview.png")


if __name__ == "__main__":
    main()
