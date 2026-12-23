#!/usr/bin/env python3
"""Traces the controller, headset, and hand sprites into src/sprite_shapes.hpp.

Usage: python3 scripts/trace_sprites.py

The controller and headset PNGs in images/cad/ come from scripts/cad_sprites.py, in
the logo style: a light body with transparent gaps and an accent thumbstick. The hand
in images/icons/ is rendered from its SVG with
`rsvg-convert -h 600 images/icons/hand-pointing.svg -o images/icons/hand-pointing.png`.
The cel-shaded copies in images/cad/shading/, one per angle, add the shadow, rim light,
and accent shadow layers.
Needs numpy and opencv-python.
"""
import sys
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "src" / "sprite_shapes.hpp"
ACCENT = (58, 145, 232)  # kAccent in src/panel_style.hpp
# The cel colours, as in scripts/cad_sprites.py. Each pixel of a shaded copy counts as its
# nearest colour.
CEL = {"body": (236, 238, 241), "shade": (178, 188, 206), "highlight": (255, 255, 255), "accent": ACCENT,
       "accent_shade": (36, 104, 184)}
EPSILON = 0.7  # outline tolerance, in sprite pixels

IMAGES = ROOT / "images"

# (name in the header, file in images/, anchor as a fraction of the image size, name of its
# shaded copies in images/cad/shading/)
SPRITES = (
    ("kControllerLeft", "cad/controller-left.png", (0.5, 0.2963), "controller-left"),
    ("kControllerRight", "cad/controller-right.png", (0.5, 0.2963), "controller-right"),
    ("kHeadset", "cad/headset-front.png", (0.5, 0.5), "headset-front"),
    ("kHand", "icons/hand-pointing.png", (1.0, 0.3567), "hand"),  # the fingertip
)


def rings(mask, height, anchor):
    """Returns the outlines of a mask, scaled so the sprite is 1 unit tall and the anchor is at 0, 0."""
    contours, _ = cv2.findContours(mask, cv2.RETR_LIST, cv2.CHAIN_APPROX_NONE)
    ax, ay = anchor[0] * mask.shape[1], anchor[1] * mask.shape[0]
    out = []
    for contour in contours:
        if cv2.contourArea(contour) < 4:
            continue
        points = cv2.approxPolyDP(contour, EPSILON, True).reshape(-1, 2)
        if len(points) >= 3:
            out.append([((x + 0.5 - ax) / height, (y + 0.5 - ay) / height) for x, y in points])
    return out


def group(label, rings_):
    lines = [f"    // {label}", "    {"]
    for ring in rings_:
        values = ", ".join(f"{x:.4f}f, {y:.4f}f" for x, y in ring)
        lines.append(f"        {{{values}}},")
    lines.append("    },")
    return lines


def emit(name, body, accent, shadings, width, height):
    lines = [f"inline const Sprite {name}{{{width / height:.4f}f,"]
    lines += group("body", body) + group("accent", accent)
    lines.append("    {")
    for angle, layers in shadings:
        lines.append(f"    {{{angle:.1f}f,")
        for label in ("shade", "highlight", "accent_shade"):
            lines += ["    " + line for line in group(label, layers[label])]
        lines.append("    },")
    lines.append("    },")
    lines.append("};")
    return "\n".join(lines)


def load(path):
    image = cv2.imread(str(path), cv2.IMREAD_UNCHANGED)
    if image is None or image.shape[2] != 4:
        raise SystemExit(f"{path} is missing or has no alpha channel")
    return image


def shading(path, anchor):
    """Traces the shadow, rim light, and accent shadow layers of one shaded copy."""
    b, g, r, a = cv2.split(load(path))
    color = np.stack([r, g, b], axis=-1).astype(int)
    names = list(CEL)
    distance = np.stack([np.abs(color - CEL[n]).sum(axis=-1) for n in names], -1)
    nearest = np.where(a > 127, distance.argmin(-1), -1)
    out = {}
    for n in ("shade", "highlight", "accent_shade"):
        mask = (nearest == names.index(n)).astype(np.uint8)
        # Edge pixels between two other colours can land nearest a third. Drop those specks.
        count, labels, stats, _ = cv2.connectedComponentsWithStats(mask)
        mask = np.isin(labels, [i for i in range(1, count) if stats[i, 4] >= 150]).astype(np.uint8)
        out[n] = rings(mask, a.shape[0], anchor)
    return out


def main():
    if len(sys.argv) != 1:
        raise SystemExit(__doc__)
    parts = []
    for name, file, anchor, stem in SPRITES:
        b, g, r, a = cv2.split(load(IMAGES / file))
        opaque = a > 127
        color = np.stack([r, g, b], axis=-1).astype(int)
        accent = opaque & (np.abs(color - ACCENT).sum(axis=-1) < 90)
        height, width = a.shape
        body_rings = rings(opaque.astype(np.uint8), height, anchor)
        accent_rings = rings(accent.astype(np.uint8), height, anchor)
        shadings = sorted((float(path.stem.split("@")[1]), shading(path, anchor))
                          for path in (IMAGES / "cad" / "shading").glob(f"{stem}@*.png"))
        parts.append(emit(name, body_rings, accent_rings, shadings, width, height))
        count = sum(len(r) for r in body_rings + accent_rings)
        shaded = sum(len(r) for _, layers in shadings for group_ in layers.values() for r in group_)
        print(f"{name}: {len(body_rings)} body rings, {len(accent_rings)} accent rings, {count} points, "
              f"{len(shadings)} shaded angles with {shaded} points")

    OUT.write_text(
        "#pragma once\n\n"
        "// The Steam Frame controllers and headset, and a pointing hand, as filled polygons\n"
        "// for the knock animations. Generated by scripts/trace_sprites.py from sprites\n"
        "// rendered from Valve's CAD files and a Tabler icon. See THIRD_PARTY_NOTICES.md\n"
        "// for the licenses of these outlines.\n\n"
        "#include <vector>\n\n"
        "namespace knockthru::sprites {\n\n"
        "// Points are in sprite heights, so a sprite is 1 unit tall. The anchor sits at 0, 0:\n"
        "// the head center on a controller, the middle of the headset, and the fingertip on\n"
        "// the hand. Rings use the even-odd rule. The body fills in the text color and the\n"
        "// accent on top of it.\n"
        "using Rings = std::vector<std::vector<float>>; // x, y pairs per ring\n\n"
        "// Cel shading for one angle, lit from the upper left of the screen. The shadow and\n"
        "// rim light go over the body, and the accent shadow over the accent.\n"
        "struct Shading {\n"
        "    float angle; // degrees counterclockwise, as draw_sprite takes it\n"
        "    Rings shade, highlight, accent_shade;\n"
        "};\n\n"
        "struct Sprite {\n"
        "    float aspect; // width over height\n"
        "    Rings body, accent;\n"
        "    std::vector<Shading> shadings; // one per angle the knock animations use\n"
        "};\n\n"
        + "\n\n".join(parts)
        + "\n\n} // namespace knockthru::sprites\n")
    print(f"Wrote {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
