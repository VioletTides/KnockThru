#!/usr/bin/env python3
"""Renders Steam Frame CAD files into the sprites in images/cad/.

Usage: python3 scripts/cad_sprites.py CAD_DIRECTORY

CAD_DIRECTORY holds Valve's STEP files from
https://gitlab.steamos.cloud/SteamHardware/SteamFrame:
  Valve_Steam_Frame_Controller_L_20260926.stp
  Valve_Steam_Frame_Controller_R_20260926.stp
  Valve_Steam_frame_core_module_20261013.stp

Needs cadquery, numpy, and opencv-python. The sprites use the logo style: a flat
light shape, a gap between the controller head and grip, the controls cut out, and
an accent thumbstick. Each sprite, and the hand icon, also gets cel-shaded copies in
images/cad/shading/, one per angle the knock animations draw it at. The headset also
gets a cel-shaded turn from its front to its face side, as frames in
images/cad/headset-turn/. The pixel sizes below assume the 2048 px render, except in
headset_turn() and turn_shade(), which work at TURN_SIZE.
"""
import sys
from pathlib import Path

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "images" / "cad"
N = 2048  # render size, in pixels
SPRITE_HEIGHT = 600  # saved sprite height, in pixels

INK = (236, 238, 241)  # kText in src/panel_style.hpp
ACCENT = (58, 145, 232)  # kAccent

CONTROLLERS = {
    "controller-left": "Valve_Steam_Frame_Controller_L_20260926.stp",
    "controller-right": "Valve_Steam_Frame_Controller_R_20260926.stp",
}
HEADSET = "Valve_Steam_frame_core_module_20261013.stp"


def disk(size):
    return cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (size, size))


def tessellate(path):
    """Imports a STEP file. Returns its triangles and each triangle's CAD face id."""
    import cadquery as cq  # here, so scripts/logo.py can use the cel code without cadquery

    shape = cq.importers.importStep(str(path))
    tris, fid = [], []
    for i, face in enumerate(shape.faces().vals()):
        vertices, indices = face.tessellate(0.05, 0.1)
        v = np.array([[p.x, p.y, p.z] for p in vertices])
        for t in indices:
            tris.append(v[list(t)])
            fid.append(i)
    return np.array(tris), np.array(fid)


def view_basis(toward, up):
    d = np.asarray(toward, float) / np.linalg.norm(toward)
    up = np.asarray(up, float) - d * np.dot(up, d)
    up /= np.linalg.norm(up)
    return np.cross(up, d), up, d


def rasterize(tris, fid, toward, up, size=N, center=None, scale=None):
    """Draws triangles in an orthographic view. Returns depth (toward the viewer) and CAD face
    ids. Without center and scale, the drawing fills 92% of the image."""
    right, up, d = view_basis(toward, up)
    p = np.stack([tris @ right, -(tris @ up), tris @ d], -1)
    if scale is None:
        lo, hi = p[..., :2].reshape(-1, 2).min(0), p[..., :2].reshape(-1, 2).max(0)
        scale = size * 0.92 / (hi - lo).max()
        offset = (size - (hi - lo) * scale) / 2 - lo * scale
    else:
        c = np.array([center @ right, -(center @ up)])
        offset = size / 2 - c * scale
    xy = np.round((p[..., :2] * scale + offset) * 4).astype(np.int32)
    depth = np.full((size, size), -1e9, np.float32)
    ids = np.full((size, size), -1, np.int32)
    for k in np.argsort(p[..., 2].mean(1)):  # far to near
        cv2.fillConvexPoly(depth, xy[k], float(p[k, :, 2].mean()), shift=2)
        cv2.fillConvexPoly(ids, xy[k], int(fid[k]), shift=2)
    return depth, ids


def render(path, toward=None, up=None):
    """Renders an orthographic view. Returns depth (toward the viewer) and CAD face ids.

    Without a direction, the thinnest bounding box axis faces the viewer.
    """
    tris, fid = tessellate(path)
    if toward is None:
        order = np.argsort(np.ptp(tris.reshape(-1, 3), axis=0))
        toward, up = np.eye(3)[order[0]], np.eye(3)[order[1]]
    return rasterize(tris, fid, toward, up)


def head_mask(depth):
    """The controller head: the high region bounded by depth jumps, without the grip collar."""
    sil = depth > -1e8
    d = np.where(sil, depth, depth[sil].min() - 20).astype(np.float32)
    gy, gx = np.gradient(d)
    jump = np.hypot(gx, gy) > 0.35
    top = d > np.percentile(d[sil], 60)
    _, lab = cv2.connectedComponents((sil & ~jump).astype(np.uint8))
    head = (lab == np.bincount(lab[top & (lab > 0)].ravel()).argmax()).astype(np.uint8)
    head = cv2.morphologyEx(head, cv2.MORPH_CLOSE, np.ones((25, 25), np.uint8))
    contours, _ = cv2.findContours(head, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    head = np.zeros_like(head)
    cv2.drawContours(head, [max(contours, key=cv2.contourArea)], -1, 1, -1)
    # A 301 px opening keeps the round rim and drops the narrower collar.
    return cv2.morphologyEx(head, cv2.MORPH_OPEN, disk(301))


def control_mask(ids, head):
    """The buttons and D-pad: CAD faces on the head that are not large dome faces."""
    u, c = np.unique(ids[head > 0], return_counts=True)
    dome = u[c > 8000]
    feat = ((head > 0) & ~np.isin(ids, dome)).astype(np.uint8)
    dist = cv2.distanceTransform(head, cv2.DIST_L2, 5)
    n, lab, st, cen = cv2.connectedComponentsWithStats(cv2.erode(feat, np.ones((7, 7), np.uint8)))
    filled = np.zeros_like(feat)
    for i in range(1, n):
        if st[i, 4] < 300 or dist[int(cen[i][1]), int(cen[i][0])] < 90:
            continue
        piece = cv2.dilate((lab == i).astype(np.uint8), np.ones((7, 7), np.uint8)) & feat
        contours, _ = cv2.findContours(piece, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        cv2.drawContours(filled, contours, -1, 1, -1)
    # Open each control with the largest disk that keeps 70% of it, to strip bezel tails.
    n, lab = cv2.connectedComponents(filled)
    out = np.zeros_like(filled)
    for i in range(1, n):
        piece = (lab == i).astype(np.uint8)
        for k in (91, 61, 45, 35, 27, 21, 15, 9):
            opened = cv2.morphologyEx(piece, cv2.MORPH_OPEN, disk(k))
            if opened.sum() >= 0.7 * piece.sum():
                break
        m, ml = cv2.connectedComponents(opened)
        if m > 2:
            opened = (ml == 1 + np.argmax(np.bincount(ml[ml > 0].ravel())[1:])).astype(np.uint8)
        out |= opened
    return out, dome


def thumbstick(depth, ids, head, dome):
    """Returns the stick center, the stick top radius, and the well radius."""
    ys, xs = np.nonzero(depth > depth.max() - 1.0)
    cx, cy = xs.mean(), ys.mean()
    angles = np.linspace(0, 2 * np.pi, 90, endpoint=False)

    def at(r, a):
        return int(cy + r * np.sin(a)), int(cx + r * np.cos(a))

    profile = np.array([[depth[at(r, a)] for r in range(400)] for a in angles])
    r_top = int(np.median(np.argmin(np.diff(profile, axis=1), axis=1)))
    dome = set(dome)
    wells = []
    for a in angles:
        r = r_top + 3
        while r < 400 and ids[at(r, a)] not in dome:
            r += 1
        wells.append(r)
    return cx, cy, r_top, int(np.median(wells))


def fitted_circle(mask, grow=0):
    """Returns a disk fitted to a mask's outline, grown by grow pixels.

    The fit runs three times, each time dropping outline points more than 4 px off the
    last circle, so a bump on one side does not pull the circle toward it.
    """
    contours, _ = cv2.findContours(mask.astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    points = max(contours, key=cv2.contourArea)[:, 0, :].astype(float)
    keep = np.ones(len(points), bool)
    for _ in range(3):
        x, y = points[keep, 0], points[keep, 1]
        (a, b, c), *_ = np.linalg.lstsq(np.stack([x, y, np.ones_like(x)], -1), x * x + y * y, rcond=None)
        cx, cy = a / 2, b / 2
        r = np.sqrt(c + cx * cx + cy * cy)
        keep = np.abs(np.hypot(points[:, 0] - cx, points[:, 1] - cy) - r) < 4
    out = np.zeros(mask.shape, np.uint8)
    cv2.circle(out, (round(cx * 4), round(cy * 4)), round((r + grow) * 4), 1, -1, cv2.LINE_8, shift=2)
    return out > 0


def controller_sprite(depth, ids):
    sil = depth > -1e8
    head = head_mask(depth)
    controls, dome = control_mask(ids, head)
    cx, cy, r_top, r_well = thumbstick(depth, ids, head, dome)

    # Drop control pieces that belong to the stick well or sit on the rim.
    well = np.zeros(sil.shape, np.uint8)
    cv2.circle(well, (int(cx), int(cy)), r_well + 8, 1, -1)
    pieces = cv2.morphologyEx(controls & (1 - well), cv2.MORPH_OPEN, disk(21))
    dist = cv2.distanceTransform(head, cv2.DIST_L2, 5)
    n, lab, st, cen = cv2.connectedComponentsWithStats(pieces)
    keep = np.zeros(sil.shape, bool)
    for i in range(1, n):
        if st[i, 4] <= 1500 or dist[int(cen[i][1]), int(cen[i][0])] <= 130:
            continue
        piece = (lab == i).astype(np.uint8)
        if np.hypot(cen[i][0] - cx, cen[i][1] - cy) < r_well + 60:
            piece = cv2.morphologyEx(piece, cv2.MORPH_OPEN, disk(101))  # bezel crescent beside a button
        keep |= piece > 0

    # Same layers as the logo: a round head, and a grip that stops 35 px short of it. The head
    # is a circle fitted to the head mask, so a scrap of the collar left in the mask does not
    # bend the gap. It strays from the CAD outline by about 5 px.
    head = fitted_circle(head).astype(np.uint8)
    grip = (sil & ~cv2.dilate(head, disk(71)).astype(bool)).astype(np.uint8)
    # A 41 px opening trims the thin slivers at the grip's top corners and keeps the trigger.
    grip = smooth(cv2.morphologyEx(grip, cv2.MORPH_OPEN, disk(41)), 4)
    body = grip | (head > 0)
    body &= ~keep
    body &= ~cv2.circle(np.zeros(sil.shape, np.uint8), (int(cx), int(cy)), r_well, 1, -1).astype(bool)
    stick = cv2.circle(np.zeros(sil.shape, np.uint8), (int(cx), int(cy)), r_top, 1, -1).astype(bool)
    return body, stick, None


def headset_sprite(depth, ids):
    """The headset front: the visor face, with a gap to the frame around it."""
    sil = depth > -1e8
    u, c = np.unique(ids[sil], return_counts=True)
    visor = np.isin(ids, u[c >= 0.5 * c.max()]).astype(np.uint8)
    visor = cv2.morphologyEx(visor, cv2.MORPH_CLOSE, disk(15))
    contours, _ = cv2.findContours(visor, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    visor = np.zeros_like(visor)
    cv2.drawContours(visor, [max(contours, key=cv2.contourArea)], -1, 1, -1)
    # Smoothing the outlines irons out the kinks at the nose, where two CAD faces meet, and
    # the bumps along the bottom edge, before the gap is cut.
    visor = smooth_outline(cv2.erode(visor, disk(121)), 40).astype(np.uint8)
    sil = smooth_outline(sil, 40)
    body = (sil & ~cv2.dilate(visor, disk(61)).astype(bool)) | (visor > 0)
    # The two front cameras: small round faces inside the visor.
    cams = np.zeros(sil.shape, bool)
    n, lab, st, cen = cv2.connectedComponentsWithStats(((ids >= 0) & (visor > 0) & ~np.isin(ids, u[c >= 0.5 * c.max()])).astype(np.uint8))
    for i in range(1, n):
        piece = (lab == i).astype(np.uint8)
        contours, _ = cv2.findContours(piece, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        perimeter = cv2.arcLength(contours[0], True)
        if st[i, 4] > 400 and 4 * np.pi * st[i, 4] / perimeter ** 2 > 0.8:  # round pieces only
            # An ellipse fitted to the piece drops the nub where a lens edge meets the camera.
            cams |= cv2.ellipse(np.zeros_like(piece), cv2.fitEllipse(contours[0]), 1, -1) > 0
    body &= ~cv2.dilate(cams.astype(np.uint8), disk(9)).astype(bool)
    return body, np.zeros_like(body), visor_surface(depth, visor > 0)


TURN_SIZE = 1024  # render size for the turn, in pixels
TURN_STEP = 6  # degrees between turn frames
TURN_HEIGHT = 480  # saved turn frame height, in pixels
LENS = (20, 24, 32)  # lens glass in the turn frames, which readme_media.py finds by color


def smooth(mask, sigma=3):
    return cv2.GaussianBlur(mask.astype(np.float32), (0, 0), sigma) > 0.5


def smooth_outline(mask, sigma):
    """Fills the largest outline of a mask after a Gaussian blur along the outline itself.

    sigma is in pixels along the outline. Unlike blurring the pixels, this evens out kinks and
    bumps up to a few sigma long, while curves much wider than sigma keep their shape.
    """
    contours, _ = cv2.findContours(mask.astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    points = max(contours, key=cv2.contourArea)[:, 0, :].astype(float)
    # Resample at 1 px steps, so sigma counts pixels along the outline.
    step = np.hypot(*np.diff(points, axis=0, append=points[:1]).T)
    at = np.concatenate([[0], np.cumsum(step)])
    even = np.arange(0, at[-1], 1.0)
    closed = np.vstack([points, points[:1]])
    points = np.stack([np.interp(even, at, closed[:, 0]), np.interp(even, at, closed[:, 1])], -1)
    reach = int(3 * sigma)
    kernel = np.exp(-0.5 * (np.arange(-reach, reach + 1) / sigma) ** 2)
    kernel /= kernel.sum()
    wrapped = np.vstack([points[-reach:], points, points[:reach]])
    points = np.stack([np.convolve(wrapped[:, i], kernel, "valid") for i in (0, 1)], -1)
    out = np.zeros(mask.shape, np.uint8)
    cv2.fillPoly(out, [np.round(points * 4).astype(np.int32)], 1, cv2.LINE_8, shift=2)
    return out > 0


def drop_specks(mask, area=400):
    """Removes separate pieces smaller than area pixels, and keeps thin lines whole."""
    n, labels, stats, _ = cv2.connectedComponentsWithStats(mask.astype(np.uint8))
    return np.isin(labels, [i for i in range(1, n) if stats[i, 4] >= area])


def headset_turn(cad):
    """Renders the headset turning from the front (0 degrees) to the face side (180), one
    frame every TURN_STEP degrees, into images/cad/headset-turn/, cel-shaded by turn_shade().

    Each frame keeps one scale and center, so the frames play as a turn. The visor outline is
    traced once on the front view and the lens outlines once on the face side. Both are lifted
    into 3D, onto a surface fitted to the visor and a plane fitted to each lens, then projected
    at every angle. A lens shows only where no part of the shell is in front of its plane.
    """
    size = TURN_SIZE
    tris, fid = tessellate(cad / HEADSET)
    points = tris.reshape(-1, 3)
    center = points.mean(0)
    scale = size * 0.92 / (2 * np.linalg.norm(points - center, axis=1).max())  # fits at every angle
    up = np.array([0.0, 1.0, 0.0])

    def toward(degrees):
        a = np.radians(degrees)
        return np.array([np.sin(a), 0.0, np.cos(a)])

    def view(degrees):
        """Depth here is measured from the headset's center, as lift() expects."""
        depth, ids = rasterize(tris, fid, toward(degrees), up, size, center, scale)
        return np.where(depth > -1e8, depth - center @ toward(degrees), depth), ids

    def lift(xy, depth, degrees):
        """Image points with depths at one angle, as 3D points."""
        right, _, d = view_basis(toward(degrees), up)
        x, y = (xy[:, 0] - size / 2) / scale, (xy[:, 1] - size / 2) / scale
        return center + x[:, None] * right - y[:, None] * up + depth[:, None] * d

    def outline(mask):
        contours, _ = cv2.findContours(mask.astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        return max(contours, key=cv2.contourArea)[:, 0, :].astype(float)

    def project(points3, degrees):
        right, _, _ = view_basis(toward(degrees), up)
        q = points3 - center
        xy = np.stack([q @ right * scale + size / 2, -(q @ up) * scale + size / 2], -1)
        mask = np.zeros((size, size), np.uint8)
        cv2.fillPoly(mask, [np.round(xy * 4).astype(np.int32)], 1, shift=2)
        return mask > 0

    # The visor: its outline and gap, as in headset_sprite, on a smooth surface fitted to its depth.
    depth, ids = view(0)
    u, c = np.unique(ids[ids >= 0], return_counts=True)
    visor = np.isin(ids, u[c >= 0.5 * c.max()])
    ys, xs = np.nonzero(visor)
    terms = lambda x, y: np.stack([x ** i * y ** j for i in range(5) for j in range(5 - i)], -1)
    norm = lambda v: (v - size / 2) / size
    coef, *_ = np.linalg.lstsq(terms(norm(xs), norm(ys)), depth[ys, xs], rcond=None)
    shape = np.zeros((size, size), np.uint8)
    cv2.drawContours(shape, [outline(cv2.morphologyEx(visor.astype(np.uint8), cv2.MORPH_CLOSE, disk(9))).astype(np.int32)],
                     -1, 1, -1)
    inner = smooth(cv2.erode(shape, disk(61)), 6).astype(np.uint8)  # as in headset_sprite, at half size
    edges = []
    for mask in (inner, smooth(cv2.dilate(inner, disk(31))).astype(np.uint8)):
        xy = outline(mask)
        edges.append(lift(xy, terms(norm(xy[:, 0]), norm(xy[:, 1])) @ coef, 0))
    visor_inner, visor_outer = edges

    # The lenses: outline, rim, and hole, each on a plane fitted to its lens.
    depth, ids = view(180)
    u, c = np.unique(ids[ids >= 0], return_counts=True)
    glass_ids = u[np.argsort(c)[-2:]]  # the two lens faces are the largest
    holes = np.zeros((size, size), np.uint8)
    lenses = []
    for gid in glass_ids:
        ys, xs = np.nonzero(ids == gid)
        a = np.stack([xs, ys, np.ones_like(xs)], -1).astype(float)
        plane, *_ = np.linalg.lstsq(a, depth[ys, xs], rcond=None)
        on_plane = lift(np.stack([xs, ys], -1).astype(float), a @ plane, 180)
        mask = smooth(ids == gid, 2).astype(np.uint8)
        holes |= cv2.dilate(mask, disk(61))

        def lifted(m):
            xy = outline(m)
            return lift(xy, np.stack([xy[:, 0], xy[:, 1], np.ones(len(xy))], -1) @ plane, 180)
        lenses.append(dict(normal=np.linalg.svd(on_plane - on_plane.mean(0))[2][2], point=on_plane.mean(0),
                           glass=lifted(mask), rim_in=lifted(cv2.dilate(mask, disk(15))),
                           rim_out=lifted(cv2.dilate(mask, disk(31))), hole=lifted(cv2.dilate(mask, disk(61)))))
    assembly = np.unique(ids[(holes > 0) & (ids >= 0)])  # the lens barrels, which never hide a lens

    yy, xx = np.mgrid[0:size, 0:size]
    frames = []
    angles = list(range(0, 181, TURN_STEP))
    for degrees in angles:
        depth, ids = view(degrees)
        sil = smooth_outline(depth > -1e8, 20)  # as in headset_sprite, at half size
        body = sil.copy()
        glass = np.zeros_like(sil)
        if degrees <= 78:  # past this, the gap is seen edge on and breaks into specks
            gap = (project(visor_outer, degrees) & ~project(visor_inner, degrees)).astype(np.uint8)
            body &= ~drop_specks(gap)
        if degrees >= 102:  # before this, the lenses are seen edge on and break into specks
            right, _, d = view_basis(toward(degrees), up)
            rays = center + ((xx - size / 2) / scale)[..., None] * right - ((yy - size / 2) / scale)[..., None] * up
            blocker = (depth > -1e8) & ~np.isin(ids, assembly)
            for lens in lenses:
                plane = ((lens["point"] - rays) @ lens["normal"]) / (d @ lens["normal"])
                clear = smooth(~(blocker & (depth > plane + 1.0)), 1.5) & sil
                rim = project(lens["rim_out"], degrees) & ~project(lens["rim_in"], degrees)
                body = (body & ~drop_specks(project(lens["hole"], degrees) & clear)) | (rim & clear)
                glass |= project(lens["glass"], degrees) & clear
        frames.append((body, glass, np.where(depth > -1e8, depth * scale, -1e9).astype(np.float32)))
        print(f"  {degrees} degrees", flush=True)

    # One crop for every frame, so the headset stays put while it turns.
    ys, xs = np.nonzero(np.any([b | g for b, g, _ in frames], axis=0))
    box = (slice(ys.min(), ys.max() + 1), slice(xs.min(), xs.max() + 1))
    folder = OUT / "headset-turn"
    folder.mkdir(parents=True, exist_ok=True)
    for degrees, (body, glass, depth) in zip(angles, frames):
        shade, light = turn_shade(body, glass, depth, degrees)
        rgba = np.zeros(body.shape + (4,), np.uint8)
        for mask, color in ((body, INK), (body & shade, SHADE), (body & light, HIGHLIGHT), (glass, LENS)):
            rgba[mask] = (*color[::-1], 255)
        cv2.imwrite(str(folder / f"{degrees:03d}.png"), shrink(rgba[box], TURN_HEIGHT), [cv2.IMWRITE_PNG_COMPRESSION, 9])
    print(f"  wrote {folder}/")


# Cel shading: one flat shadow tone and a white rim light, lit from the upper left. Light
# stays fixed on screen while a sprite turns, so each angle the knock animations draw a
# sprite at gets its own copy, named name@angle.png.
LIGHT = np.array([-0.45, 0.55, 0.7]) / np.linalg.norm([-0.45, 0.55, 0.7])  # x right, y up, z out
SHADE = (178, 188, 206)  # kShade in src/panel_style.hpp
SHADE_ACCENT = (36, 104, 184)  # kShadeAccent
HIGHLIGHT = (255, 255, 255)  # kHighlight
BAKES = {"controller-left": (-35,), "controller-right": (35, 128), "headset-front": (0,), "hand": (22,)}
RIM = 0.08  # how far the far rim reaches, as a fraction of the part's size


def toward_light(angle):
    """The direction toward the light in a sprite's own image coordinates (y down), for a
    sprite drawn turned counterclockwise by angle degrees."""
    x, y = np.array([LIGHT[0], -LIGHT[1]]) / np.hypot(LIGHT[0], LIGHT[1])
    a = np.radians(angle)
    return np.array([x * np.cos(a) - y * np.sin(a), x * np.sin(a) + y * np.cos(a)])


def shift(mask, d):
    m = np.float32([[1, 0, d[0]], [0, 1, d[1]]])
    return cv2.warpAffine(mask.astype(np.uint8), m, mask.shape[::-1], flags=cv2.INTER_NEAREST).astype(bool)


def filled(mask):
    contours, _ = cv2.findContours(mask.astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    return cv2.drawContours(np.zeros(mask.shape, np.uint8), contours, -1, 1, -1).astype(bool)


def parts(mask, min_area=3000):
    n, labels, stats, _ = cv2.connectedComponentsWithStats(mask.astype(np.uint8))
    return [labels == i for i in range(1, n) if stats[i, 4] >= min_area]


def far_rim(part, solid, toward, frac):
    """The side of a part facing away from the light: the part minus its solid outline moved
    toward the light, as on a rounded edge."""
    return part & ~shift(solid, toward * frac * np.sqrt(solid.sum()))


def clean(shade, within, close, area, sigma):
    """Rounds off a shadow so it traces to a few smooth polygons."""
    m = cv2.morphologyEx(shade.astype(np.uint8), cv2.MORPH_OPEN, disk(close))
    m = cv2.morphologyEx(m, cv2.MORPH_CLOSE, disk(close))
    out = np.zeros(m.shape, bool)
    for p in parts(m, area):
        out |= smooth_outline(p, sigma)
    return out & within


def reach_edges(shade, body, band=7):
    """Smoothing pulls a shadow a pixel or two back from its part's edge. This fills that
    sliver wherever the shadow comes near the edge, so no light hairline shows."""
    shade = shade.copy()
    for p in parts(body):
        edge = p & ~cv2.erode(p.astype(np.uint8), disk(band)).astype(bool)
        shade |= edge & cv2.dilate((shade & p).astype(np.uint8), disk(band + 4)).astype(bool)
    return shade


def closed_outline(mask, notch=301):
    """The outline with the headset's nose notch filled, so the rims run straight past it.
    notch is the closing disk's size, in pixels."""
    solid = filled(mask)
    return cv2.morphologyEx(solid.astype(np.uint8), cv2.MORPH_CLOSE, disk(notch)).astype(bool) | solid


def visor_surface(depth, visor):
    """The visor's depth as one smooth surface, a degree 5 polynomial fitted across all its CAD
    faces, in pixels. Its slope gives the light-to-shadow sweep."""
    sil = depth > -1e8
    px = np.where(sil, depth, 0) * (N * 0.4 / np.ptp(depth[sil]))
    terms = lambda x, y: np.stack([x ** i * y ** j for i in range(6) for j in range(6 - i)], -1)
    ys, xs = np.nonzero(visor & sil)
    pick = np.random.default_rng(0).choice(len(xs), min(len(xs), 60000), replace=False)
    t = terms((xs - N / 2) / N, (ys - N / 2) / N)
    coef, *_ = np.linalg.lstsq(t[pick], px[ys[pick], xs[pick]], rcond=None)
    surface = px.astype(np.float32)
    surface[ys, xs] = t @ coef
    return surface


def lit(surface, sil, blur=10):
    """How much each pixel faces the light, from 0 to 1, by the slope of the surface."""
    w = sil.astype(np.float32)
    d = cv2.GaussianBlur(np.where(sil, surface, 0), (0, 0), blur) / np.maximum(cv2.GaussianBlur(w, (0, 0), blur), 1e-6)
    gy, gx = np.gradient(d)
    n = np.dstack([-gx, gy, np.ones_like(d)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    return np.clip(n @ LIGHT, 0, 1)


def headset_shade(body, surface, toward):
    """The visor gets the light-to-shadow sweep from its surface. The frame around it takes the
    visor's tone across the gap, from the nearest point inside the visor, so the band at the
    nose matches the visor above it. Both get a far rim from the outline with the nose filled."""
    visor = max(parts(body), key=lambda p: p.sum())
    frame = body & ~visor
    rim = body & ~shift(closed_outline(body), toward * RIM * np.sqrt(closed_outline(body).sum()))
    sweep = clean((lit(surface, body | visor) < 0.6) & visor, visor, close=25, area=20000, sigma=40)
    # Sampled 30 px inside the visor, because the smoothed sweep pulls back from its edge.
    inner = cv2.erode(visor.astype(np.uint8), disk(61)).astype(bool)
    _, nearest = cv2.distanceTransformWithLabels((~inner).astype(np.uint8), cv2.DIST_L2, 5,
                                                 labelType=cv2.DIST_LABEL_PIXEL)
    lookup = np.zeros(nearest.max() + 1, bool)
    lookup[nearest[inner]] = sweep[inner]
    across = frame & lookup[nearest]
    shade = clean((rim | sweep) & visor, visor, close=9, area=2000, sigma=10)
    shade |= clean((rim | across) & frame, frame, close=5, area=1500, sigma=10)
    return reach_edges(shade, body)


def fitted_surface(depth, within, degree=3):
    """A smooth surface fitted to the depth inside a mask, as a polynomial of the given degree.
    Each refit drops the points far behind the last one, so deep pockets like the lens wells do
    not pull it in."""
    n = depth.shape[0]
    terms = lambda x, y: np.stack([x ** i * y ** j for i in range(degree + 1) for j in range(degree + 1 - i)], -1)
    ys, xs = np.nonzero(within)
    pick = np.random.default_rng(0).choice(len(xs), min(len(xs), 40000), replace=False)
    t = terms((xs[pick] - n / 2) / n, (ys[pick] - n / 2) / n)
    z = depth[ys[pick], xs[pick]]
    keep = np.ones(len(z), bool)
    for _ in range(3):
        coef, *_ = np.linalg.lstsq(t[keep], z[keep], rcond=None)
        r = z - t @ coef
        keep = r > -2.5 * r[keep].std()
    yy, xx = np.mgrid[0:n, 0:n]
    return (terms((xx.ravel() - n / 2) / n, (yy.ravel() - n / 2) / n) @ coef).reshape(n, n).astype(np.float32)


def turn_shade(body, glass, depth, degrees):
    """Cel masks for one headset turn frame, shadow and rim light, with the light fixed on
    screen as in the bakes. depth is in pixels. The sweep comes from a degree 3 surface fitted
    to the frame's depth, which keeps the shell's broad curve and drops its seams and vents.
    On the face side the lens wells still bend that fit, so past 90 degrees a dome raised from
    the outline blends in, which tips each edge toward its own side."""
    toward = toward_light(0)
    outline = closed_outline(body | glass, 151)
    reach = np.sqrt(outline.sum())
    dome = cv2.GaussianBlur(cv2.distanceTransform(outline.astype(np.uint8), cv2.DIST_L2, 5), (0, 0), reach * 0.08)
    has = depth > -1e8
    surface = fitted_surface(depth, body & has) + 1.5 * np.clip((degrees - 90) / 90, 0, 1) * np.sqrt(dome * reach)
    facing = body & ~shift(outline, -toward * RIM * reach)  # the edge toward the light stays lit
    sweep = body & (lit(surface, has, 6) < 0.6) & ~facing
    rim = body & ~shift(outline, toward * RIM * reach)
    shade = reach_edges(clean(rim | sweep, body, close=5, area=1000, sigma=10), body, band=4)
    near = body & ~shift(outline, -toward * 0.03 * reach)
    return shade, near & ~shade


def part_shade(body, toward):
    """A far rim on each part. On a controller the head, the top part, also throws a shadow
    onto the top of the grip."""
    pieces = parts(body)
    shade = np.zeros(body.shape, bool)
    for p in pieces:
        shade |= far_rim(p, filled(p), toward, RIM)
    if len(pieces) > 1:
        head = min(pieces, key=lambda p: np.nonzero(p)[0].mean())
        cast = shift(filled(head), -toward * RIM * 1.4 * np.sqrt(filled(head).sum()))
        for p in pieces:
            if p is not head:
                shade |= p & cast
    return reach_edges(shade, body)


def cel(body, accent, angle, surface=None, outline=filled):
    """Returns cel masks for one angle: shadow, rim light, and the accent's shadow."""
    toward = toward_light(angle)
    shade = headset_shade(body, surface, toward) if surface is not None else part_shade(body, toward)
    near = np.zeros(body.shape, bool)
    for p in ([body] if surface is not None else parts(body)):
        solid = outline(p)
        near |= p & ~shift(solid, -toward * 0.03 * np.sqrt(solid.sum()))
    accent_shade = np.zeros(body.shape, bool)
    for p in parts(accent, 300):
        accent_shade |= far_rim(p, filled(p), toward, RIM * 1.6)
    return shade, near & ~shade, accent_shade


def cel_sprite(body, accent, angle, surface=None):
    shade, light, accent_shade = cel(body, accent, angle, surface, closed_outline if surface is not None else filled)
    rgba = np.zeros(body.shape + (4,), np.uint8)
    for mask, color in ((body, INK), (body & shade, SHADE), (body & light, HIGHLIGHT), (accent, ACCENT),
                        (accent & accent_shade, SHADE_ACCENT)):
        rgba[mask] = (*color[::-1], 255)
    ys, xs = np.nonzero(rgba[..., 3])
    return shrink(rgba[ys.min():ys.max() + 1, xs.min():xs.max() + 1], SPRITE_HEIGHT)


def cel_hand(path, up=4):
    """Cel copies of the hand icon, which comes from an SVG rather than the CAD. The shading
    runs at up times the size and is blended back down over the icon's own edges."""
    image = cv2.imread(str(path), cv2.IMREAD_UNCHANGED)
    h, w = image.shape[:2]
    body = cv2.resize(image[..., 3], (w * up, h * up), interpolation=cv2.INTER_LINEAR) > 127
    for angle in BAKES["hand"]:
        shade, light, _ = cel(body, np.zeros_like(body), angle)
        rgb = np.full((h, w, 3), INK[::-1], np.float32)
        for mask, color in ((shade, SHADE), (light, HIGHLIGHT)):
            cover = cv2.resize(mask.astype(np.float32), (w, h), interpolation=cv2.INTER_AREA)[..., None]
            rgb = rgb * (1 - cover) + np.array(color[::-1], np.float32) * cover
        out = OUT / "shading" / f"hand@{angle}.png"
        cv2.imwrite(str(out), np.dstack([rgb, image[..., 3]]).clip(0, 255).astype(np.uint8))
        print(f"  wrote {out.relative_to(ROOT)}")


def compose(body, accent):
    rgba = np.zeros(body.shape + (4,), np.uint8)
    rgba[body] = (*INK[::-1], 255)  # cv2 writes BGRA
    rgba[accent] = (*ACCENT[::-1], 255)
    ys, xs = np.nonzero(rgba[..., 3])
    return shrink(rgba[ys.min():ys.max() + 1, xs.min():xs.max() + 1], SPRITE_HEIGHT)


def shrink(rgba, height):
    """Scales an RGBA image to a height. It premultiplies first, so the edges do not pick up
    the transparent pixels' colour."""
    a = rgba[..., 3:].astype(np.float32) / 255
    pre = np.dstack([rgba[..., :3] * a, a * 255])
    small = cv2.resize(pre, (round(rgba.shape[1] * height / rgba.shape[0]), height), interpolation=cv2.INTER_AREA)
    alpha = small[..., 3:] / 255
    out = np.dstack([small[..., :3] / np.maximum(alpha, 1e-6), small[..., 3:]])
    return np.clip(out, 0, 255).astype(np.uint8)


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    cad = Path(sys.argv[1])
    OUT.mkdir(parents=True, exist_ok=True)
    jobs = [(name, step, (0, 0, 1), (0, 1, 0), controller_sprite) for name, step in CONTROLLERS.items()]
    jobs.append(("headset-front", HEADSET, None, None, headset_sprite))
    (OUT / "shading").mkdir(exist_ok=True)
    for name, step, toward, up, make in jobs:
        print(name, flush=True)
        depth, ids = render(cad / step, toward, up)
        body, accent, surface = make(depth, ids)
        path = OUT / f"{name}.png"
        cv2.imwrite(str(path), compose(body, accent))
        print(f"  wrote {path.relative_to(ROOT)}")
        for angle in BAKES[name]:
            path = OUT / "shading" / f"{name}@{angle}.png"
            cv2.imwrite(str(path), cel_sprite(body, accent, angle, surface))
            print(f"  wrote {path.relative_to(ROOT)}")
    print("hand", flush=True)
    cel_hand(ROOT / "images" / "icons" / "hand-pointing.png")
    print("headset-turn", flush=True)
    headset_turn(cad)


if __name__ == "__main__":
    main()
