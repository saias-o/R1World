"""The Korean landmarks, South and North, described in `sculpt.py`'s vocabulary.

The same rules as `landmark_recipes.py`: a recipe draws what its builders or
its surveyors published, and where the published record stops it says what it
read from photographs instead. Most Joseon buildings have no published total
height, so their storeys are proportioned on dated, located photographs at the
scale of a measured dimension -- an OSM footprint, a bay published in metres
-- and each docstring names which is which.

**Timber architecture** is assembled from a few parts shared by every hall and
gate: a stone platform or gate base, round posts painted red ochre, a band of
bracket sets in dancheong green, and `sculpt.eaved_roof`, whose eaves rise and
reach out at the corners. Painted timber is drawn in its averaged colour;
granite, roof tiles and plaster wear the project's own photographed scans at
their real size, averaged to the albedos below (CLAUDE.md rule 2).

**Albedos.** Dancheong is a green ground (뇌록, a green earth) carrying red,
blue and white patterns; seen from the courtyard it averages to a dark
blue-green. Columns are seokganju, a red iron oxide, darker than it looks in
sunlit photographs. Giwa are fired grey clay, about as dark as slate.
"""

from __future__ import annotations

import math

from .landmark_recipes import DARK_GLASS, GILT, SHADOW, _plaque, _ring_faces, _square_faces
from .sculpt import (
    Eaves, Face, Finish, Opening, Sculpt, arcade, beam, box, cap, eaved_roof, ellipse, ellipsoid, grid,
    lathe, loft, ngon, panel, positive, prism, rect, slab, sphere_profile, spike, tube,
)

# ── finishes ────────────────────────────────────────────────────────────────

GRANITE = Finish("Korean granite, dressed blocks", (0.31, 0.30, 0.28), 0.85, family="ashlar")
GRANITE_ROUGH = Finish("Korean granite, rough-hewn", (0.27, 0.26, 0.24), 0.9, family="ashlar_rough")
PAVING = Finish("Granite paving slabs", (0.29, 0.28, 0.26), 0.9, family="step_stone")
GIWA = Finish("Giwa, grey clay roof tiles", (0.085, 0.09, 0.095), 0.8, family="tile_grey")
DANCHEONG = Finish("Dancheong, green ground with red and blue patterns", (0.055, 0.13, 0.105), 0.8)
RAFTER_ENDS = Finish("Dancheong rafter ends and soffit boards", (0.045, 0.09, 0.075), 0.85)
COLUMN_RED = Finish("Seokganju red ochre, painted posts", (0.19, 0.062, 0.045), 0.8)
LATTICE = Finish("Lattice doors and windows, red frames on paper", (0.21, 0.13, 0.095), 0.85)
RIDGE = Finish("Ridge, lime plaster sides", (0.30, 0.30, 0.285), 0.9)
FINIAL = Finish("Ridge-end finial, dark fired clay", (0.06, 0.06, 0.065), 0.8)
GABLE = Finish("Gable infill, painted boards", (0.13, 0.07, 0.055), 0.85)
PLASTER = Finish("Lime plaster", (0.31, 0.30, 0.28), 0.9, family="render_solid")
PARAPET = Finish("Parapet, grey brick", (0.14, 0.14, 0.14), 0.88)
PARAPET_PANEL = Finish("Parapet panel, lime framed in red", (0.30, 0.27, 0.25), 0.9)
COPING = Finish("Parapet coping tiles", (0.08, 0.085, 0.09), 0.8)
TIMBER_DARK = Finish("Unpainted weathered timber", (0.12, 0.09, 0.065), 0.9, family="timber_solid")


# ── shared parts of a timber building ───────────────────────────────────────

def _posts(s: Sculpt, xs, zs, y0: float, y1: float, radius: float, perimeter_only: bool = True,
           base: Finish | None = GRANITE) -> None:
    """Round posts on a grid of x and z lines, standing on stone bases."""
    for i, x in enumerate(xs):
        for j, z in enumerate(zs):
            outer = i in (0, len(xs) - 1) or j in (0, len(zs) - 1)
            if perimeter_only and not outer:
                continue
            lathe(s, COLUMN_RED, [(radius, y0), (radius * 0.9, y1)], sides=8, cx=x, cz=z, crease=50.0)
            # Only a hall's heavy posts show their stone bases.
            if base is not None and s.lod == 0 and radius >= 0.35:
                box(s, base, x, y0 - 0.05, z, radius * 2.6, 0.35, radius * 2.6)


def _brackets(s: Sculpt, cx: float, cz: float, length: float, depth: float, y0: float,
              height: float, reach: float, layers: int = 3, sets: float = 0.0) -> None:
    """The bracket sets (공포) between the posts and the eaves: layers of
    corbels stepping out, drawn as stepped bands whose undersides catch the
    shadow, with the gaps between the sets recessed on the outermost layer.
    `sets` is the spacing of the sets in metres (다포: several per bay); 0
    draws the band plain, for a small gate whose sets nobody counts."""
    if s.lod >= 2:
        prism(s, DANCHEONG, rect(length + reach, depth + reach, cx, cz), y0, y0 + height, top=False)
        return
    step = height / layers
    for k in range(layers):
        grow = reach * (k + 1) / layers
        ring = rect(length + 2 * grow, depth + 2 * grow, cx, cz)
        y = y0 + k * step
        if k == layers - 1 and s.lod == 0 and sets > 0:
            prism(s, DANCHEONG, ring, y, y + step, top=False, bottom=True, walls=False)
            for face, size in _ring_faces(ring, y):
                count = max(1, int(size / sets))
                panel(s, DANCHEONG, face, 0.0, size, 0.0, step,
                      arcade(size, count, step * 0.25, step * 0.92, size / count * 0.55, rise=0.0),
                      depth=0.25, recess=RAFTER_ENDS)
        else:
            prism(s, DANCHEONG, ring, y, y + step, top=False, bottom=True)


def _lattice_walls(s: Sculpt, cx: float, cz: float, xs, zs, y0: float, y1: float,
                   doors_on=("front", "back", "left", "right"), sill: float = 0.45) -> None:
    """Walls between the outer posts: each bay a frame of lattice doors."""
    width = xs[-1] - xs[0]
    depth = zs[-1] - zs[0]
    ring = rect(width, depth, cx, cz)
    for face, size in _ring_faces(ring, y0):
        along = abs(face.u[0]) > 0.5
        lines = xs if along else zs
        bays = [abs(b - a) for a, b in zip(lines, lines[1:])]
        openings, cursor = [], 0.0
        for bay in bays:
            if bay > 1.2:
                openings.append(Opening(cursor + 0.32, cursor + bay - 0.32, sill, y1 - y0 - 0.55))
            cursor += bay
        panel(s, LATTICE, face, 0.0, size, 0.0, y1 - y0, openings if s.lod < 2 else [],
              depth=0.12, recess=LATTICE)


def _bays(total: float, widths) -> list[float]:
    """Post lines across `total` metres, bay widths in proportion to `widths`."""
    scale = total / sum(widths)
    lines, x = [-total * 0.5], -total * 0.5
    for w in widths:
        x += w * scale
        lines.append(x)
    return lines


def _platform(s: Sculpt, finish: Finish, ring, y0: float, y1: float, rail: float = 0.0,
              post: float = 2.2, rail_finish: Finish | None = None) -> None:
    """A stone platform (기단, 월대) and, when `rail` > 0, its balustrade:
    posts every `post` metres and a rail along their tops."""
    prism(s, finish, ring, y0, y1)
    if rail <= 0.0 or s.lod >= 2:
        return
    rail_finish = rail_finish or finish
    ring = positive(ring)
    for i in range(len(ring)):
        a, b = ring[i], ring[(i + 1) % len(ring)]
        length = math.dist(a, b)
        count = max(1, round(length / post))
        inset = 0.25 / length
        for k in range(count + 1 if s.lod == 0 else 0):
            t = min(1 - inset, max(inset, k / count))
            x, z = a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t
            box(s, rail_finish, x, y1, z, 0.24, rail, 0.24)
        p, q = (a[0], y1 + rail * 0.82, a[1]), (b[0], y1 + rail * 0.82, b[1])
        beam(s, rail_finish, p, q, 0.16, 0.16)


def _stairs(s: Sculpt, finish: Finish, cx: float, cz: float, width: float, y0: float, y1: float,
            towards: tuple[float, float], tread: float = 0.38) -> None:
    """A flight from y0 up to y1 whose foot lies along `towards` from (cx, cz)."""
    rise = y1 - y0
    count = max(1, int(round(rise / 0.17))) if s.lod == 0 else max(1, int(round(rise / 0.5)))
    run = rise / 0.17 * tread if s.lod == 0 else rise / 0.17 * tread
    tx, tz = towards
    for k in range(count):
        top = y0 + rise * (k + 1) / count
        # Each step reaches from the platform edge out to its own nosing.
        out = run * (1.0 - k / count)
        x0, z0 = cx, cz
        x1, z1 = cx + tx * out, cz + tz * out
        lx, lz = min(x0, x1), min(z0, z1)
        hx, hz = max(x0, x1), max(z0, z1)
        if abs(tx) > 0.5:
            ring = rect(hx - lx, width, (lx + hx) * 0.5, cz)
        else:
            ring = rect(width, hz - lz, cx, (lz + hz) * 0.5)
        prism(s, finish, ring, y0 if k == 0 else y0 + rise * k / count - 0.01, top)


def _gate_base(s: Sculpt, finish: Finish, width: float, depth: float, height: float, arches,
               cz: float = 0.0) -> None:
    """A stone gate base (육축) pierced front to back by round-headed passages.
    `arches` are (centre along the front, width, springing height)."""
    ring = rect(width, depth, 0.0, cz)
    prism(s, finish, ring, -2.0, height, walls=False)
    front = Face((-width * 0.5, cz + depth * 0.5), (1.0, 0.0), -2.0)
    openings = [Opening(width * 0.5 + c - w * 0.5, width * 0.5 + c + w * 0.5, 2.0, 2.0 + spring, w * 0.5, 10)
                for c, w, spring in arches]
    panel(s, finish, front, 0.0, width, 0.0, height + 2.0, openings, depth=depth, through=True,
          recess=SHADOW)
    for sign in (-1.0, 1.0):
        side = Face((sign * width * 0.5, cz + sign * depth * 0.5), (0.0, -sign), -2.0)
        panel(s, finish, side, 0.0, depth, 0.0, height + 2.0)


def _parapet(s: Sculpt, width: float, depth: float, y0: float, height: float, cz: float = 0.0,
             thickness: float = 0.6, holes: float = 2.4, panels: bool = True, cx: float = 0.0) -> None:
    """The parapet (여장) round a gate base's top, under a coping of tiles:
    grey brick with lime panels (`panels`, a palace gate) or with loopholes
    (a city gate)."""
    outer = rect(width, depth, cx, cz)
    inner = rect(width - 2 * thickness, depth - 2 * thickness, cx, cz)
    lip = rect(width + 0.3, depth + 0.3, cx, cz)
    from .sculpt import _wall
    mesh = s.mesh(PARAPET)
    top = y0 + height + 0.25
    for i in range(4):
        j = (i + 1) % 4
        # The wall's inner face, up to the coping's top, facing the walk.
        _wall(mesh, inner[j], inner[i], y0, top)
        # The coping: its top from the lip to the inner face, and the
        # underside of the lip where it overhangs the wall.
        cap(s.mesh(COPING), [lip[i], lip[j], inner[j], inner[i]], top)
        cap(s.mesh(COPING), [lip[i], lip[j], outer[j], outer[i]], y0 + height, up=False)
    for face, size in _ring_faces(outer, y0):
        count = max(1, int(size / holes))
        if not panels:
            panel(s, PARAPET, face, 0.0, size, 0.0, height,
                  arcade(size, count, height * 0.35, height * 0.6, size / count * 0.86, rise=0.0)
                  if s.lod == 0 else [], depth=0.25, recess=SHADOW)
            continue
        panel(s, PARAPET, face, 0.0, size, 0.0, height)
        if s.lod < 2:
            # Lime panels framed in red between the grey brick, one a bay.
            for k in range(count):
                mid = size * (k + 0.5) / count
                _plaque(s, PARAPET_PANEL, face, mid - 0.38, mid + 0.38, height * 0.18, height * 0.82, 0.03)
    # The coping overhangs the wall a hand's breadth.
    prism(s, COPING, lip, y0 + height, top, top=False)


def _palace_wall(s: Sculpt, ring, height: float) -> None:
    """A palace wall (궁장): stone below, lime plaster above, a tiled cap."""
    prism(s, GRANITE_ROUGH, ring, -1.0, height * 0.45, top=False)
    prism(s, PLASTER, ring, height * 0.45, height, top=False)
    xs = [p[0] for p in ring]
    zs = [p[1] for p in ring]
    cx, cz = (min(xs) + max(xs)) * 0.5, (min(zs) + max(zs)) * 0.5
    length, thick = max(xs) - min(xs), max(zs) - min(zs)
    eaved_roof(s, GIWA, cx, cz, length, thick, height, 0.55, Eaves(0.35, 0.0, 0.0, 1.0, 0.18),
               kind="gabled", columns=4, rows=2)


def _timber_storey(s: Sculpt, cx: float, cz: float, xs, zs, y0: float, y1: float, radius: float,
                   walls: bool = True, open_front: bool = False) -> None:
    """One storey of posts on the outer lines, with lattice walls between."""
    _posts(s, [cx + x for x in xs], [cz + z for z in zs], y0, y1, radius)
    if walls:
        _lattice_walls(s, cx, cz, xs, zs, y0, y1 - 0.25)


# ── Gyeongbokgung: Gwanghwamun ──────────────────────────────────────────────

def gwanghwamun() -> Sculpt:
    """Gwanghwamun, the main gate of Gyeongbokgung, as rebuilt in 2010.

    Measured: the stone base is the OSM footprint (way 170199440), 31.1 x
    13.0 m, with the palace walls' stubs to x = +-24.7 m; the middle passage
    is 18 chuk wide, the side ones 14.5 (Encyclopedia of Korean Culture),
    5.45 and 4.4 m; the pavilion's front is about 24 m with an 8.5 m middle
    bay, its floors 174.1 and 110.7 m2 (Seoul Shinmun, 14 August 2010). Read
    on a frontal photograph from 170 m (Huntsmanleader, 20 December 2023,
    CC0) at the middle passage's scale: the base 7.6 m high and its parapet
    1.3 m, the lower storey 26.9 m wide, its eaves at 12.3 m, the upper eaves
    at 17.6 m, the ridge at 21.8 m once its depth behind the eaves is
    allowed for; both roofs hipped (우진각), 37 and 34.5 m from tip to tip. Recipe +x runs along the gate (OSM: 91.55 deg); +z is
    the front, facing the square to the south.
    """
    s = Sculpt()
    base_h, cz = 7.6, 0.45
    _gate_base(s, GRANITE, 31.1, 13.0, base_h, [(-7.3, 4.4, 3.0), (0.0, 5.45, 3.05), (7.3, 4.4, 3.0)],
               cz=cz)
    _parapet(s, 31.1, 13.0, base_h, 1.3, cz=cz)
    # The palace walls the gate stands in, as far as its OSM outline reaches.
    _palace_wall(s, rect(4.3, 7.0, 17.65, -1.4), 5.2)
    _palace_wall(s, rect(4.3, 7.0, -17.6, -1.4), 5.2)
    _palace_wall(s, rect(5.0, 3.5, 22.2, -2.6), 4.4)
    _palace_wall(s, rect(5.0, 3.5, -22.1, -2.6), 4.4)
    # The lower storey: three bays by two, on the base's top.
    xs = _bays(26.9, (8.4, 9.5, 8.4))
    zs = _bays(6.5, (1.0, 1.0))
    floor = base_h + 0.1
    prism(s, TIMBER_DARK, rect(27.6, 7.2, 0.0, cz), base_h, floor + 0.15)
    _posts(s, xs, [cz + z for z in zs], floor, 10.5, 0.36)
    _lattice_walls(s, 0.0, cz, xs, zs, floor + 0.15, 10.3)
    _brackets(s, 0.0, cz, 26.9, 6.5, 10.5, 1.25, 0.8, sets=2.0)
    eaved_roof(s, GIWA, 0.0, cz, 26.9, 6.5, 12.3, 3.6, Eaves(4.2, 1.1, 0.8, 1.8, 0.55),
               kind="hipped", soffit=RAFTER_ENDS, ridge=RIDGE, columns=18, rows=6, upto=0.66)
    # The upper storey: a red railing, then lattice under the upper brackets.
    up_xs = _bays(24.0, (7.75, 8.5, 7.75))
    up_zs = _bays(4.6, (1.0,))
    y_up = 14.0
    prism(s, TIMBER_DARK, rect(24.8, 5.4, 0.0, cz), 12.8, y_up)
    _posts(s, up_xs, [cz + z for z in up_zs], y_up, 16.5, 0.3, base=None)
    _lattice_walls(s, 0.0, cz, up_xs, up_zs, y_up + 0.9, 16.3)
    _rail(s, rect(25.4, 6.0, 0.0, cz), y_up, 0.95)
    _brackets(s, 0.0, cz, 24.0, 4.6, 16.5, 1.0, 0.75, sets=2.0)
    eaved_roof(s, GIWA, 0.0, cz, 24.0, 4.6, 17.6, 3.4, Eaves(4.4, 1.1, 0.8, 1.8, 0.55),
               kind="hipped", soffit=RAFTER_ENDS, ridge=RIDGE, ornament=FINIAL, columns=18, rows=8)
    return s


def _rail(s: Sculpt, ring, y0: float, height: float) -> None:
    """A red timber railing round a gallery: posts and two rails."""
    _platform(s, COLUMN_RED, ring, y0 - 0.12, y0, rail=height, post=2.4, rail_finish=COLUMN_RED)


# ── Gyeongbokgung: Geunjeongjeon and its courtyard ─────────────────────────

def _gate_pavilion(s: Sculpt, cx: float, cz: float, length: float, depth: float, y0: float,
                   eave1: float, eave2: float, ridge_top: float, upper_inset: float,
                   lower_overhang: float, upper_overhang: float, lift: float = 0.8) -> None:
    """A two-roofed timber gate (중층 문) standing on a low platform: three
    bays of posts with plank doors, a hipped skirt, a short upper storey, a
    hipped roof. Heights are absolute."""
    xs = _bays(length, (1.0, 1.15, 1.0))
    zs = _bays(depth, (1.0, 1.0))
    _posts(s, [cx + x for x in xs], [cz + z for z in zs], y0, eave1 - 1.4, 0.32)
    _brackets(s, cx, cz, length, depth, eave1 - 1.4, 1.0, 0.55, layers=2)
    up_l, up_d = length - 2 * upper_inset, depth - 2 * upper_inset
    d2 = depth * 0.5 + lower_overhang
    upto = max(0.15, min(0.9, 1.0 - (up_d * 0.5) / d2))
    eaved_roof(s, GIWA, cx, cz, length, depth, eave1, (eave2 - eave1) * 0.9 / max(upto, 0.15) ** 1.6,
               Eaves(lower_overhang, lift, lift * 0.6, 1.6, 0.42), kind="hipped", soffit=RAFTER_ENDS,
               ridge=RIDGE, columns=10, rows=4, upto=upto)
    floor_top = eave1 + (eave2 - eave1) * 0.62
    prism(s, TIMBER_DARK, rect(up_l + 0.8, up_d + 0.8, cx, cz), eave1 + 0.6, floor_top)
    up_xs = _bays(up_l, (1.0, 1.15, 1.0))
    up_zs = _bays(up_d, (1.0,))
    _posts(s, [cx + x for x in up_xs], [cz + z for z in up_zs], floor_top, eave2 - 1.0, 0.26, base=None)
    _lattice_walls(s, cx, cz, up_xs, up_zs, floor_top, eave2 - 1.05)
    _brackets(s, cx, cz, up_l, up_d, eave2 - 1.0, 0.85, 0.5, layers=2)
    rise = ridge_top - eave2 - 0.7
    eaved_roof(s, GIWA, cx, cz, up_l, up_d, eave2, rise, Eaves(upper_overhang, lift, lift * 0.6, 1.7, 0.45),
               kind="hipped", soffit=RAFTER_ENDS, ridge=RIDGE, ornament=FINIAL, columns=10, rows=5,
               ridge_size=(0.55, 0.65))


def _cloister_wing(s: Sculpt, x0: float, z0: float, x1: float, z1: float, eave: float, ridge: float,
                   inner_side: str, spacing: float = 5.0, overhang: float = 1.25) -> None:
    """One wing of a covered gallery (행각): a gabled roof along the wing over
    posts on its courtyard side and a plastered wall on its outer side.
    (x0, z0)-(x1, z1) is the wing's outline under its eaves; `inner_side`
    names the side facing the courtyard: "+x", "-x", "+z" or "-z"."""
    along_x = (x1 - x0) >= (z1 - z0)
    cx, cz = (x0 + x1) * 0.5, (z0 + z1) * 0.5
    length = (x1 - x0) if along_x else (z1 - z0)
    width = (z1 - z0) if along_x else (x1 - x0)
    posts_w = width - 2 * overhang
    rise = ridge - eave
    if along_x:
        eaved_roof(s, GIWA, cx, cz, length - 2 * overhang, posts_w, eave, rise,
                   Eaves(overhang, 0.25, 0.0, 1.3, 0.3), kind="gabled", soffit=RAFTER_ENDS, ridge=RIDGE,
                   gable=GABLE, columns=max(4, int(length / 9)), rows=3, ridge_size=(0.45, 0.5))
    else:
        sub = Sculpt(s.lod)
        eaved_roof(sub, GIWA, 0.0, 0.0, length - 2 * overhang, posts_w, eave, rise,
                   Eaves(overhang, 0.25, 0.0, 1.3, 0.3), kind="gabled", soffit=RAFTER_ENDS, ridge=RIDGE,
                   gable=GABLE, columns=max(4, int(length / 9)), rows=3, ridge_size=(0.45, 0.5))
        s.merge(sub, lambda p: (cx + p[2], p[1], cz - p[0]), lambda n: (n[2], n[1], -n[0]))
    # Posts along the courtyard side, a wall along the outside.
    count = max(1, int((length - 2 * overhang) / spacing))
    half_w = posts_w * 0.5
    sign = 1.0 if inner_side.startswith("+") else -1.0
    for k in range(count + 1):
        t = -0.5 + k / count
        a = t * (length - 2 * overhang)
        x, z = (cx + a, cz + sign * half_w) if along_x else (cx + sign * half_w, cz + a)
        lathe(s, COLUMN_RED, [(0.24, 0.0), (0.22, eave - 0.6)], sides=6, cx=x, cz=z)
    wall = rect(length - 2 * overhang, 0.5, cx, cz - sign * half_w) if along_x else \
        rect(0.5, length - 2 * overhang, cx - sign * half_w, cz)
    prism(s, GRANITE_ROUGH, wall, -0.5, 0.9, top=False)
    prism(s, PLASTER, wall, 0.9, eave - 0.6, top=False)
    floor = rect(length - 2 * overhang + 0.6, posts_w + 0.6, cx, cz) if along_x else \
        rect(posts_w + 0.6, length - 2 * overhang + 0.6, cx, cz)
    prism(s, GRANITE, floor, -0.5, 0.45)
    beam(s, DANCHEONG, (x0 + overhang, eave - 0.6, cz + sign * half_w) if along_x else (cx + sign * half_w, eave - 0.6, z0 + overhang),
         (x1 - overhang, eave - 0.6, cz + sign * half_w) if along_x else (cx + sign * half_w, eave - 0.6, z1 - overhang),
         0.35, 0.55)


def geunjeongjeon() -> Sculpt:
    """Geunjeongjeon, the throne hall of Gyeongbokgung (1867), its courtyard
    and the gallery round it.

    Measured: the posts, the bracket bands and the roofs from OSM's 3D
    survey of the hall (building parts 1569283607-1569283660): five bays by
    five, 30.2 x 20.8 m between post centres, the posts 4.6 m, the lower
    roof's eaves at 7.3 m and the upper roof from 14.2 to 25.4 m above the
    upper terrace; the two terraces (월대) and the hall's platform from the
    1930 survey plan (B004580, public domain) at the posts' scale; the
    gallery (행각) from its OSM outline (way 279961015) and Geunjeongmun from
    its own (way 279958876). Proportioned on a frontal photograph (Basile
    Morin, 5 June 2024, CC BY-SA 4.0): the lower tier 1.25 m, the terraces
    2.6 m, the ridge 27 m above the courtyard. The upper roof is a hip-gable
    (팔작), the lower a skirt. Recipe +x runs along the hall (OSM: 92.3 deg);
    +z is its front, facing Geunjeongmun to the south.
    """
    s = Sculpt()
    # The courtyard (조정): rough granite paving and the raised royal way.
    prism(s, PAVING, rect(94.0, 117.0, -0.45, 26.6), -0.6, 0.05)
    prism(s, PAVING, rect(6.4, 47.0, 0.0, 60.0), 0.05, 0.2)
    if s.lod == 0:
        # The rank stones (품계석), twelve a side along the royal way.
        for k in range(12):
            z = 38.0 + k * 3.65
            for x in (-6.0, 6.0):
                box(s, GRANITE, x, 0.05, z, 0.5, 0.95, 0.38)
    # The two terraces (월대) and the hall's platform (기단), with stairs.
    lower = rect(51.8, 55.3, 0.0, 5.75)
    upper = rect(43.0, 44.5, 0.0, 5.2)
    _platform(s, GRANITE, lower, -0.6, 1.25, rail=0.85, post=4.6)
    _platform(s, GRANITE, upper, 1.25, 2.6, rail=0.85, post=4.6)
    prism(s, GRANITE, rect(34.4, 25.0, 0.0, 0.0), 2.6, 3.6)
    for z_edge, y0, y1 in ((33.4, 0.05, 1.25), (27.45, 1.25, 2.6), (12.5, 2.6, 3.6)):
        _stairs(s, GRANITE, 0.0, z_edge, 7.4, y0, y1, (0.0, 1.0))
    for sx in (-1.0, 1.0):
        _stairs(s, GRANITE, sx * 25.9, 18.0, 4.6, 0.05, 1.25, (sx, 0.0))
        _stairs(s, GRANITE, sx * 21.5, 15.0, 4.6, 1.25, 2.6, (sx, 0.0))
    # The hall: five bays by five.
    xs = [-15.1, -9.85, -3.4, 3.4, 9.85, 15.1]
    zs = [-10.4, -5.2, -1.75, 1.75, 5.2, 10.4]
    _posts(s, xs, zs, 3.6, 8.23, 0.4)
    _lattice_walls(s, 0.0, 0.0, xs, zs, 3.6, 8.0, sill=0.0)
    _brackets(s, 0.0, 0.0, 30.2, 20.8, 8.23, 2.26, 1.1, sets=2.3)
    eaved_roof(s, GIWA, 0.0, 0.0, 30.2, 20.8, 10.1, 13.9, Eaves(3.9, 1.25, 1.0, 1.5, 0.6),
               kind="hipped", soffit=RAFTER_ENDS, ridge=RIDGE, columns=20, rows=5, upto=0.37,
               ridge_size=(0.8, 0.9))
    prism(s, TIMBER_DARK, rect(28.0, 18.6, 0.0, 0.0), 12.5, 13.2)
    up_xs = [-13.6, -9.95, -3.5, 3.5, 9.95, 13.6]
    up_zs = [-8.9, -5.3, -1.85, 1.85, 5.3, 8.9]
    _posts(s, up_xs, up_zs, 13.17, 14.59, 0.36, base=None)
    _lattice_walls(s, 0.0, 0.0, up_xs, up_zs, 13.2, 14.55, sill=0.15)
    _brackets(s, 0.0, 0.0, 27.2, 17.8, 14.59, 2.25, 1.4, sets=2.3)
    eaved_roof(s, GIWA, 0.0, 0.0, 27.2, 17.8, 16.7, 9.4, Eaves(4.5, 1.4, 1.0, 1.9, 0.65),
               kind="hip-gable", soffit=RAFTER_ENDS, ridge=RIDGE, gable=GABLE, ornament=FINIAL,
               gable_run=0.44, columns=22, rows=9, ridge_size=(1.0, 1.15))
    # The gallery round the courtyard, open toward it; its two-storey
    # pavilions in the middle of the east and west wings.
    _cloister_wing(s, -60.1, -41.4, 56.6, -31.9, 4.3, 7.4, "+z")
    _cloister_wing(s, 46.7, -31.9, 56.6, 93.8, 4.3, 7.4, "-x")
    _cloister_wing(s, -60.1, -31.9, -47.6, 93.2, 4.3, 7.4, "+x")
    _cloister_wing(s, 10.1, 84.4, 46.7, 93.8, 4.3, 7.4, "-z")
    _cloister_wing(s, -47.6, 84.4, -10.7, 93.2, 4.3, 7.4, "-z")
    for cx, cz in ((60.7, 42.9), (-62.3, 40.0)):
        _gate_pavilion(s, cx, cz, 9.0, 7.0, 0.45, 4.6, 8.4, 12.0, 0.8, 1.5, 1.6, lift=0.6)
    # Geunjeongmun, the courtyard's gate.
    prism(s, GRANITE, rect(21.0, 13.0, -0.3, 90.4), -0.5, 0.6)
    _gate_pavilion(s, -0.3, 90.4, 15.6, 7.0, 0.6, 6.0, 10.6, 15.4, 0.9, 2.6, 2.8, lift=0.8)
    return s


# ── Gyeongbokgung: Gyeonghoeru ──────────────────────────────────────────────

def gyeonghoeru() -> Sculpt:
    """Gyeonghoeru, the banquet pavilion on its island in the palace pond (1867).

    Published: seven bays by five, 34.4 x 28.5 m, on 48 stone pillars 4.7 m
    high, the outer 24 square and the inner 24 round (Encyclopedia of Korean
    Culture; Seoul Metropolitan Government). Proportioned on the 1930 survey
    photograph of its east front (B004674, public domain) at the pillars'
    scale: the open upper floor behind a railing, the eaves 10.6 m and the
    ridge about 20.5 m above the island's platform, which stands 1.6 m over
    the bank. One hip-gable roof (OSM roof:shape=hipped-and-gabled). Recipe +x
    runs north along the seven bays (OSM: 1.97 deg); +z is the east front.
    """
    s = Sculpt()
    island = rect(41.5, 35.5)
    _platform(s, GRANITE, island, -3.0, 1.6, rail=0.8, post=3.0)
    xs = _bays(34.4, (1.0,) * 7)
    zs = _bays(28.5, (1.0,) * 5)
    top = 1.6 + 4.7
    for i, x in enumerate(xs):
        for j, z in enumerate(zs):
            outer = i in (0, len(xs) - 1) or j in (0, len(zs) - 1)
            inner = i in (1, len(xs) - 2) or j in (1, len(zs) - 2)
            if outer:
                box(s, GRANITE, x, 1.6, z, 1.1, 4.7, 1.1)
            elif inner or (j == 2 and i in (2, 4)):
                lathe(s, GRANITE, [(0.46, 1.6), (0.44, top)], sides=10, cx=x, cz=z)
    # The timber floor over the pillars, the railing round its edge.
    prism(s, TIMBER_DARK, rect(35.6, 29.7), top, top + 0.65, bottom=True)
    _rail(s, rect(35.2, 29.3), top + 0.65, 0.9)
    _posts(s, xs, zs, top + 0.65, top + 4.1, 0.3, base=None)
    # The inner rooms' lattice partitions behind the open gallery.
    _lattice_walls(s, 0.0, 0.0, xs[1:-1], zs[1:-1], top + 0.65, top + 3.9)
    _brackets(s, 0.0, 0.0, 34.4, 28.5, top + 4.1, 0.75, 0.5, layers=2)
    eaved_roof(s, GIWA, 0.0, 0.0, 34.4, 28.5, 12.2, 8.6, Eaves(3.4, 0.8, 0.8, 1.9, 0.55),
               kind="hip-gable", soffit=RAFTER_ENDS, ridge=RIDGE, gable=GABLE, ornament=FINIAL,
               gable_run=0.4, columns=22, rows=9, ridge_size=(0.9, 1.0))
    return s


# ── the city gates of Hanyang ───────────────────────────────────────────────

def _two_roofed_gate(s: Sculpt, cx: float, cz: float, base_top: float, posts: tuple[float, float],
                     upper: tuple[float, float], eave1: float, eave2: float, ridge_top: float,
                     overhang: tuple[float, float], lift: float, kind: str = "hipped",
                     bays: tuple = (1.0, 1.0, 1.15, 1.0, 1.0), sets: float = 1.4) -> None:
    """The timber pavilion (문루) of a city gate on its stone base: a lower
    storey of posts and plank walls under a hipped skirt, an upper storey of
    lattice behind a railing, and the main roof. Heights are absolute."""
    length, depth = posts
    up_l, up_d = upper
    xs = [cx + x for x in _bays(length, bays)]
    zs = [cz + z for z in _bays(depth, (1.0, 1.0))]
    floor = base_top + 0.1
    prism(s, TIMBER_DARK, rect(length + 0.8, depth + 0.8, cx, cz), base_top, floor + 0.15)
    bracket_h = min(1.3, (eave1 - floor) * 0.3)
    _posts(s, xs, zs, floor, eave1 - bracket_h - 0.2, 0.36)
    _lattice_walls(s, cx, cz, [x - cx for x in xs], [z - cz for z in zs], floor + 0.15, eave1 - bracket_h - 0.4)
    _brackets(s, cx, cz, length, depth, eave1 - bracket_h - 0.2, bracket_h, 0.75, sets=sets)
    d2 = depth * 0.5 + overhang[0]
    upto = max(0.2, min(0.92, 1.0 - (up_d * 0.5) / d2))
    floor2 = eave1 + (eave2 - eave1) * 0.38
    rise1 = (floor2 + 0.3 - eave1) / upto ** 1.6
    eaved_roof(s, GIWA, cx, cz, length, depth, eave1, rise1, Eaves(overhang[0], lift, lift * 0.7, 1.6, 0.55),
               kind="hipped", soffit=RAFTER_ENDS, ridge=RIDGE, columns=18, rows=6, upto=upto)
    prism(s, TIMBER_DARK, rect(up_l + 0.8, up_d + 0.8, cx, cz), eave1 + 0.5, floor2)
    up_xs = [cx + x for x in _bays(up_l, bays)]
    up_zs = [cz + z for z in _bays(up_d, (1.0, 1.0))]
    bracket2 = min(1.15, (eave2 - floor2) * 0.3)
    _posts(s, up_xs, up_zs, floor2, eave2 - bracket2 - 0.15, 0.3, base=None)
    _lattice_walls(s, cx, cz, [x - cx for x in up_xs], [z - cz for z in up_zs], floor2 + 0.8,
                   eave2 - bracket2 - 0.3)
    _rail(s, rect(up_l + 1.2, up_d + 1.2, cx, cz), floor2, 0.9)
    _brackets(s, cx, cz, up_l, up_d, eave2 - bracket2 - 0.15, bracket2, 0.7, sets=sets)
    rise2 = ridge_top - eave2 - 0.6
    eaved_roof(s, GIWA, cx, cz, up_l, up_d, eave2, rise2, Eaves(overhang[1], lift, lift * 0.7, 1.75, 0.55),
               kind=kind, soffit=RAFTER_ENDS, ridge=RIDGE, ornament=FINIAL, gable=GABLE, columns=18, rows=8,
               ridge_size=(0.75, 0.85))


def _sloped_wall(s: Sculpt, x0: float, x1: float, z: float, thick: float, h0: float, h1: float) -> None:
    """A stretch of fortress wall stepping down from h0 at x0 to h1 at x1."""
    steps = 4 if s.lod == 0 else 2
    for k in range(steps):
        a = x0 + (x1 - x0) * k / steps
        b = x0 + (x1 - x0) * (k + 1) / steps
        h = h0 + (h1 - h0) * (k + 0.5) / steps
        prism(s, GRANITE_ROUGH, rect(abs(b - a) + 0.02, thick, (a + b) * 0.5, z), -1.5, h)


def sungnyemun() -> Sculpt:
    """Sungnyemun (Namdaemun), the great south gate of Seoul, restored in 2013.

    Measured: the OSM outline (relation 10647050) is the roof seen from the
    air, 34.3 x 21.5 m from eave tip to eave tip, its long side at 132.6 deg.
    Published: five bays by two in two storeys, hipped roofs (우진각), one
    arched passage whose width and height are about equal (Journal of
    Architectural History 19-2, 2010). Proportioned at the roof's scale on a
    photograph of the restored gate (27 April 2013, CC BY-SA 3.0): the base
    8.6 m high under a 1.3 m parapet with loopholes, the eaves at 13.2 and
    18.4 m, the ridge near 22 m; the fortress wall's restored stubs slope
    down on both sides. Recipe +x runs along the gate (132.6 deg); +z is its
    front, to the south-west.
    """
    s = Sculpt()
    base_top = 8.6
    ring = rect(30.5, 14.0)
    prism(s, GRANITE_ROUGH, rect(31.6, 15.0), -2.0, 0.8)
    prism(s, GRANITE_ROUGH, ring, 0.8, base_top, walls=False)
    front = Face((-15.25, 7.0), (1.0, 0.0), 0.8)
    panel(s, GRANITE_ROUGH, front, 0.0, 30.5, 0.0, base_top - 0.8,
          [Opening(15.25 - 2.7, 15.25 + 2.7, 0.0, 3.0, 2.7, 10)], depth=14.0, through=True, recess=SHADOW)
    for sign in (-1.0, 1.0):
        side = Face((sign * 15.25, sign * 7.0), (0.0, -sign), 0.8)
        panel(s, GRANITE_ROUGH, side, 0.0, 14.0, 0.0, base_top - 0.8)
        _sloped_wall(s, sign * 15.2, sign * 30.0, 0.0, 9.0, base_top - 1.2, 4.5)
    _parapet(s, 30.5, 14.0, base_top, 1.3, panels=False, holes=1.9)
    _two_roofed_gate(s, 0.0, 0.0, base_top, (25.6, 11.6), (22.6, 8.8), 13.2, 18.4, 22.0, (3.6, 3.8), 1.1)
    return s


def heunginjimun() -> Sculpt:
    """Heunginjimun (Dongdaemun), the great east gate of Seoul (1869), and
    its half-moon outer wall (옹성).

    Measured on its OSM outline (way 765957003): the base 26.8 m along the
    wall line and 17.1 m deep, the wall's stubs to 52 m, the ongseong a ring
    6 m thick round a 19 m court in front of the gate, open to the north.
    Published: five bays by two in two storeys, hipped roofs (Encyclopedia of
    Korean Culture). Proportioned like Sungnyemun, a little lower. Recipe +x
    runs north along the wall line (350.5 deg); +z is the front, east, where
    the ongseong stands.
    """
    s = Sculpt()
    base_top = 7.6
    bx, bz = 2.4, -7.35
    prism(s, GRANITE_ROUGH, rect(27.4, 17.7, bx, bz), -2.0, 0.6)
    prism(s, GRANITE_ROUGH, rect(26.8, 17.1, bx, bz), 0.6, base_top, walls=False)
    front = Face((bx - 13.4, bz + 8.55), (1.0, 0.0), 0.6)
    panel(s, GRANITE_ROUGH, front, 0.0, 26.8, 0.0, base_top - 0.6,
          [Opening(13.4 - 2.6, 13.4 + 2.6, 0.0, 3.0, 2.6, 10)], depth=17.1, through=True, recess=SHADOW)
    for sign in (-1.0, 1.0):
        side = Face((bx + sign * 13.4, bz + sign * 8.55), (0.0, -sign), 0.6)
        panel(s, GRANITE_ROUGH, side, 0.0, 17.1, 0.0, base_top - 0.6)
    _parapet(s, 26.8, 17.1, base_top, 1.2, panels=False, holes=1.9, cx=bx, cz=bz)
    # The fortress wall's stubs south and north of the base.
    _sloped_wall(s, -11.0, -27.0, -8.5, 13.0, 6.4, 5.4)
    _sloped_wall(s, 15.8, 25.2, -5.65, 20.4, 6.4, 5.8)
    # The ongseong: a crenellated ring from the base's south end round the
    # front to its open north end.
    ox, oz = 1.5, 2.5
    inner_r, outer_r = 19.4, 25.6
    start, end = math.radians(97.0), math.radians(-60.0)
    n = 22 if s.lod == 0 else 10
    angles = [start + (end - start) * k / n for k in range(n + 1)]

    def at(r: float, a: float):
        return (ox - r * math.sin(a), oz + r * math.cos(a))

    outer = [at(outer_r, a) for a in angles]
    inner = [at(inner_r, a) for a in angles]
    for k in range(n):
        prism(s, GRANITE_ROUGH, [outer[k], outer[k + 1], inner[k + 1], inner[k]], -1.5, 5.4)
        if s.lod < 2:
            lip = [at(outer_r, angles[k]), at(outer_r, angles[k + 1]),
                   at(outer_r - 0.7, angles[k + 1]), at(outer_r - 0.7, angles[k])]
            prism(s, PARAPET, lip, 5.4, 6.5)
    _two_roofed_gate(s, bx, bz, base_top, (22.0, 9.6), (19.6, 7.6), 12.0, 16.6, 20.2, (3.4, 3.6), 1.0)
    return s


# ── Namsan: N Seoul Tower ───────────────────────────────────────────────────

TOWER_CONCRETE = Finish("White-painted concrete", (0.32, 0.32, 0.31), 0.8, family="concrete_solid")
MAST_RED = Finish("Aviation red paint", (0.36, 0.05, 0.045), 0.6)
MAST_WHITE = Finish("Aviation white paint", (0.33, 0.33, 0.32), 0.6)
STEEL_GREY = Finish("Grey-painted steel", (0.12, 0.125, 0.13), 0.6, metallic=0.3)
OBSERVATORY_GLASS = Finish("Observatory glazing, reflective", (0.10, 0.12, 0.14), 0.15, metallic=0.5)

# The tower plaza (OSM way 1214950317) in the recipe frame: +x north, +z east,
# the origin on the tower's axis.
_NAMSAN_PLAZA = ((19.82, -22.68), (6.73, -19.29), (4.64, -26.51), (2.13, -25.80), (-0.38, -35.94),
                 (-30.66, -26.82), (-14.64, 31.52), (-10.19, 30.81), (-8.96, 35.86), (11.21, 32.33),
                 (9.08, 23.38), (17.57, 21.31), (18.09, 23.17), (31.49, 19.67), (30.58, 15.64),
                 (44.54, 11.80), (42.93, 5.72), (35.27, -23.24), (34.26, -27.04))

# The mast from the observatory's crown up: (bottom, top, radius at the
# bottom, radius at the top, paint), banded as on the photographs.
_NAMSAN_MAST = ((141.3, 153.0, 3.1, 2.9, MAST_RED), (153.0, 170.0, 2.9, 2.6, MAST_WHITE),
                (170.0, 181.0, 2.0, 1.8, MAST_RED), (181.0, 190.0, 1.6, 1.45, MAST_WHITE),
                (190.0, 201.0, 1.3, 1.15, MAST_RED), (201.0, 207.0, 1.1, 1.0, MAST_WHITE),
                (207.0, 215.0, 0.9, 0.8, MAST_RED), (215.0, 224.0, 0.75, 0.65, MAST_WHITE))


def _banded_drum(s: Sculpt, radius: float, bands, sides: int = 32) -> None:
    """A drum of horizontal bands, each (bottom, top, finish): window rows
    between white spandrels, drawn as one surface so no seam shows."""
    profile = [(radius, bands[0][0])] + [(radius, top) for _, top, _ in bands]
    lathe(s, bands[0][2], profile, sides=sides, crease=30.0,
          pattern=lambda j, i: bands[j][2])


def n_seoul_tower() -> Sculpt:
    """N Seoul Tower (YTN Seoul Tower) on the summit of Namsan, 1975.

    Published: 236.7 m to the antenna's tip, the antenna 101 m long, the
    observatory at about 136 m (Structurae; CTBUH); the shaft 10 m across,
    the observatory 30 m (great-towers.com). OSM's parts give the observatory
    at 88-112 m and 23.5 m across, which the published heights and every
    photograph contradict: the observation wins (CLAUDE.md rule 4). The plaza
    building is its OSM outline (way 1214950317). Proportioned on a distant
    photograph (Devianagloria, 11 September 2023, CC BY-SA 4.0) at the
    observatory's published width: the dish under the observatory from 100
    to 106.5 m, the wide drum to 120.7 m, the narrow one to 133.4 m, the
    crown to 141.3 m, the mast's red and white bands; the ring platform at
    40 m and the base drum on a photograph of the foot (Eugene Lim, 16 April
    2014, CC BY 2.0). Recipe +x is north; the tower is round.
    """
    s = Sculpt()
    # The plaza: two storeys round the tower's foot, glazed below.
    prism(s, DARK_GLASS, _NAMSAN_PLAZA, -6.0, 4.2, top=False)
    prism(s, TOWER_CONCRETE, _NAMSAN_PLAZA, 4.2, 9.0)
    # The foot: a white drum, a ring platform, a glazed lift hall, a second ring.
    lathe(s, TOWER_CONCRETE, [(6.75, -2.0), (6.75, 26.0), (0.0, 26.0)], sides=28, crease=30.0)
    for y in (26.0, 39.4):
        lathe(s, STEEL_GREY, [(0.0, y - 0.9), (9.8, y - 0.9), (10.0, y), (0.0, y)], sides=28, crease=30.0)
    lathe(s, DARK_GLASS, [(6.0, 26.0), (6.0, 39.4)], sides=20)
    if s.lod < 2:
        for k in range(8):
            a = math.tau * k / 8
            beam(s, MAST_WHITE, (6.1 * math.cos(a), 26.0, 6.1 * math.sin(a)),
                 (6.1 * math.cos(a), 39.4, 6.1 * math.sin(a)), 0.5)
    # The shaft, then the dish under the observatory, ribbed on its underside.
    lathe(s, TOWER_CONCRETE, [(5.3, 39.4), (5.3, 100.0)], sides=28)
    lathe(s, STEEL_GREY, [(5.3, 100.0), (14.6, 106.0), (15.0, 106.5)], sides=32, crease=30.0)
    # The observatory: a wide drum, then a narrower one, window rows between
    # white bands, and the crown under the mast.
    _banded_drum(s, 15.0, ((106.5, 107.5, MAST_WHITE), (107.5, 112.5, OBSERVATORY_GLASS),
                           (112.5, 113.5, MAST_WHITE), (113.5, 119.5, OBSERVATORY_GLASS),
                           (119.5, 120.7, MAST_WHITE)))
    lathe(s, MAST_WHITE, [(15.0, 120.7), (12.5, 120.7)], sides=32)
    _banded_drum(s, 12.5, ((120.7, 121.5, MAST_WHITE), (121.5, 125.0, OBSERVATORY_GLASS),
                           (125.0, 126.0, MAST_WHITE), (126.0, 130.0, OBSERVATORY_GLASS),
                           (130.0, 131.0, MAST_WHITE), (131.0, 132.6, OBSERVATORY_GLASS),
                           (132.6, 133.4, MAST_WHITE)))
    lathe(s, MAST_WHITE, [(12.5, 133.4), (10.0, 133.4), (10.0, 134.5)], sides=32, crease=30.0)
    _banded_drum(s, 10.0, ((134.5, 135.6, DARK_GLASS), (135.6, 136.5, MAST_WHITE)), sides=28)
    lathe(s, MAST_WHITE, [(10.0, 136.5), (7.0, 136.5), (7.0, 139.0), (4.5, 139.0), (4.5, 141.3),
                          (0.0, 141.3)], sides=24, crease=30.0)
    # The mast: banded sections, its antenna arrays, and the tip. Seen from
    # across the city the mast is one tapering spike, as thin as it looks.
    if s.lod < 2:
        for y0, y1, r0, r1, paint in _NAMSAN_MAST:
            lathe(s, paint, [(r0, y0), (r1, y1), (0.0, y1)], sides=10, crease=40.0)
        for y, reach in ((145.0, 4.6), (149.5, 4.4), (158.0, 3.6), (186.0, 2.4)):
            if s.lod == 0:
                beam(s, MAST_WHITE if y > 153.0 else MAST_RED, (-reach, y, 0.0), (reach, y, 0.0), 0.35)
                beam(s, MAST_WHITE if y > 153.0 else MAST_RED, (0.0, y, -reach), (0.0, y, reach), 0.35)
        spike(s, MAST_RED, (0.0, 224.0, 0.0), (0.0, 236.7, 0.0), 1.1)
    else:
        spike(s, MAST_RED, (0.0, 141.3, 0.0), (0.0, 236.7, 0.0), 5.4)
    return s


# ── Jamsil: Lotte World Tower ───────────────────────────────────────────────

LOTTE_GLASS = Finish("Silver glass with white frit", (0.19, 0.21, 0.23), 0.25, metallic=0.4)


def _rounded_square(half: float, radius: float, seam: tuple[float, float] = (0.0, 0.0),
                    arc: int = 7) -> list[tuple[float, float]]:
    """A square of half-width `half` whose corners are rounded to `radius`,
    counter-clockwise from the +x side; `seam` = (width, depth) cuts a slot
    into the (+x, +z) and (-x, -z) corners. Every call gives the same number
    of points, so rings of any size can be lofted or gridded together."""
    width, depth = seam
    radius = min(radius, half)
    inner = half - radius
    points = []
    for k, (sx, sz) in enumerate(((1, 1), (-1, 1), (-1, -1), (1, -1))):
        cx, cz = sx * inner, sz * inner
        a0 = math.pi * 0.5 * k
        angles = [a0 + math.pi * 0.5 * q / (arc - 1) for q in range(arc)]
        if k in (0, 2) and width > 0.0:
            mid = a0 + math.pi * 0.25
            delta = math.asin(min(0.95, width * 0.5 / max(radius, 1e-6)))
            # The same number of points either side of the slot at every
            # size, spread evenly, so that no face twists between two rings.
            m = arc // 2
            lower = [a0 + (mid - delta - a0) * q / m for q in range(m)]
            upper = [mid + delta + (a0 + math.pi * 0.5 - mid - delta) * q / m for q in range(1, m + 1)]
            arc_points = [(cx + radius * math.cos(a), cz + radius * math.sin(a)) for a in lower]
            for a in (mid - delta, mid + delta):
                p = (cx + radius * math.cos(a), cz + radius * math.sin(a))
                q = (p[0] - math.cos(mid) * depth, p[1] - math.sin(mid) * depth)
                arc_points += [p, q] if a < mid else [q, p]
            arc_points += [(cx + radius * math.cos(a), cz + radius * math.sin(a)) for a in upper]
        else:
            arc_points = [(cx + radius * math.cos(a), cz + radius * math.sin(a)) for a in angles]
        points += arc_points
    return points


def _ring_surface(s: Sculpt, finish: Finish, levels, pattern=None, crease: float = 40.0) -> None:
    """Rings stacked at their heights, joined smoothly where they curve and
    sharply where they turn: each face looks out along its own ring's edge,
    which is right even inside a slot, where the axis says nothing."""
    rows = [[(x, y, z) for x, z in ring] for ring, y in levels]
    rings = [ring for ring, _ in levels]
    ys = [y for _, y in levels]

    def facing(j: int, centre):
        # The ring at the face's own height: between two rows a slot moves
        # in as the tower narrows, and the row below would put its walls on
        # the wrong side of the face.
        t = (centre[1] - ys[j]) / (ys[j + 1] - ys[j]) if ys[j + 1] != ys[j] else 0.0
        ring = [(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t) for a, b in zip(rings[j], rings[j + 1])]
        best, out = float("inf"), (1.0, 0.0, 0.0)
        for i in range(len(ring)):
            p, q = ring[i], ring[(i + 1) % len(ring)]
            dx, dz = q[0] - p[0], q[1] - p[1]
            length = math.hypot(dx, dz)
            if length < 1e-9:
                continue
            t = max(0.0, min(1.0, ((centre[0] - p[0]) * dx + (centre[2] - p[1]) * dz) / length ** 2))
            d = math.hypot(centre[0] - p[0] - dx * t, centre[2] - p[1] - dz * t)
            if d < best - 1e-9:
                best, out = d, (dz / length, 0.0, -dx / length)
        return out

    grid(s, finish, rows, closed=True, crease=crease, pattern=pattern, facing=facing)


def _clip(ring, nx: float, nz: float, offset: float):
    """The part of a ring where nx*x + nz*z >= offset (Sutherland-Hodgman)."""
    out = []
    for i in range(len(ring)):
        p, q = ring[i], ring[(i + 1) % len(ring)]
        dp, dq = p[0] * nx + p[1] * nz - offset, q[0] * nx + q[1] * nz - offset
        if dp >= 0:
            out.append(p)
        if (dp >= 0) != (dq >= 0):
            t = dp / (dp - dq)
            out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return out


def lotte_world_tower() -> Sculpt:
    """Lotte World Tower, Jamsil (KPF, 2017), 554.5 m.

    Measured: the plan, a square of 71.5 m with corners rounded to 21 m, is
    OSM's base part (way 879571752, to 199.7 m), and so are the slots of the
    seam at two opposite corners (way 879571750) and the crown's two halves
    rising 34.5 m from 520 m on either side of a 7 m gap (ways 635073462,
    635073469, 635073470); the crown is 25 m across at its foot. Published:
    the taper starts above the offices, about a third of the way up (KPF;
    ENR), and the seam runs the whole height and opens at the top. The
    curve between, straight at its foot and steepest under the crown, is
    proportioned on a silhouette photographed from its foot (Ox1997cow,
    12 May 2019, CC BY-SA 3.0). Recipe +x runs along one face (OSM:
    67.4 deg); the seams are at the (+x, +z) and (-x, -z) corners.
    """
    s = Sculpt()
    arc = 7 if s.lod == 0 else 4
    seam = (3.6, 2.2)

    def half_at(y: float) -> float:
        if y <= 200.0:
            return 35.75
        t = (y - 200.0) / 320.0
        return 35.75 - 23.15 * t ** 1.6

    heights = [-3.0, 200.0] + [200.0 + 320.0 * k / (16 if s.lod == 0 else 8)
                               for k in range(1, (16 if s.lod == 0 else 8) + 1)]
    levels = [(_rounded_square(half_at(y), 0.6 * half_at(y), seam, arc), y) for y in heights]
    # The slot's two walls and its back, in the dark glass the seam reads as.
    m = arc // 2
    slot = {m, m + 1, m + 2}
    slot |= {(2 * m + 4) + arc + k for k in slot}
    _ring_surface(s, LOTTE_GLASS, levels, pattern=lambda j, i: DARK_GLASS if i in slot else LOTTE_GLASS)
    # The roof of the tower under the crown, round the gap.
    top = levels[-1][0]
    cap(s.mesh(LOTTE_GLASS), top, 520.0)
    # The crown: the plan's two halves either side of the diagonal through
    # the seams, leaning in as they rise, their tops cut back to the gap.
    gap = 3.5
    plain = _rounded_square(half_at(520.0), 0.6 * half_at(520.0), arc=arc)
    n = (-1.0 / math.sqrt(2.0), 1.0 / math.sqrt(2.0))
    for sign in (1.0, -1.0):
        piece = _clip(plain, sign * n[0], sign * n[1], gap)
        # The point of the half nearest the gap, which the top leans to.
        ax, az = sign * n[0] * gap, sign * n[1] * gap
        lean = [(ax + (x - ax) * 0.9, az + (z - az) * 0.9) for x, z in piece]
        tip = [((ax + (x - ax) * 0.55), (az + (z - az) * 0.55)) for x, z in piece]
        loft(s, LOTTE_GLASS, [(piece, 520.0), (lean, 547.0), (tip, 554.5)])
    return s


# ── Gyeongju: Cheomseongdae ─────────────────────────────────────────────────

SILLA_GRANITE = Finish("Silla granite, weathered and lichened", (0.30, 0.25, 0.18), 0.9,
                       family="ashlar_rough")

# The body's profile, (radius, height): a bell whose lower courses stand
# almost upright, flaring most at mid-height and closing into a cylinder for
# its top nine courses.
_CHEOMSEONGDAE = ((2.465, 0.5), (2.40, 1.3), (2.32, 2.0), (2.25, 2.64), (2.10, 3.33),
                  (1.935, 4.03), (1.75, 4.72), (1.60, 5.42), (1.50, 6.11), (1.44, 6.46),
                  (1.425, 6.8), (1.425, 8.6))


def cheomseongdae() -> Sculpt:
    """Cheomseongdae, the Silla observatory in Gyeongju (7th century).

    Published: 9.17 m high; 27 courses of about 30 cm on a base of two
    square tiers, 5.36 and 5.18 m a side; the body 4.93 m across at its
    foot and 2.85 m at its top; a square window about 95 cm a side on the
    south, its sill 4.16 m up, over courses 13 to 15, facing 16 deg east of
    south; a frame of long stones in two tiers, laid crosswise, on the top;
    stones at the 19th-20th and 25th-26th courses running through the wall
    (Encyclopedia of Korean Culture; Cultural Heritage Administration).
    The body's curve is measured on a frontal photograph (Bernard Gagnon,
    6 October 2022, CC0) at the published diameters. Recipe +z faces the
    window; +x runs at 74 deg.
    """
    s = Sculpt()
    # The base: the lower tier mostly buried, the upper one 5.18 m a side.
    prism(s, SILLA_GRANITE, rect(5.36, 5.36), -0.35, 0.12)
    prism(s, SILLA_GRANITE, rect(5.18, 5.18), 0.12, 0.5)
    lathe(s, SILLA_GRANITE, list(_CHEOMSEONGDAE) + [(1.10, 8.6)], sides=28, crease=35.0)
    # The hollow inside, seen over the rim.
    lathe(s, SHADOW, [(1.10, 8.6), (1.10, 8.15), (0.0, 8.15)], sides=14, crease=35.0)
    # The window: a dark opening between two jamb stones under a lintel.
    def surface_z(y: float) -> float:
        for (r0, y0), (r1, y1) in zip(_CHEOMSEONGDAE, _CHEOMSEONGDAE[1:]):
            if y0 <= y <= y1:
                return r0 + (r1 - r0) * (y - y0) / (y1 - y0)
        return _CHEOMSEONGDAE[-1][0]
    sill, size = 4.2, 0.95
    # Flush with the wall at the sill, where the bell is widest.
    slab(s, SHADOW, rect(size, size, 0.0, sill + size * 0.5), (0.0, 0.0, surface_z(sill) + 0.03),
         (1.0, 0.0, 0.0), (0.0, 1.0, 0.0), 0.06)
    for x in (-0.65, 0.65):
        box(s, SILLA_GRANITE, x, sill - 0.05, surface_z(sill) - 0.2, 0.32, size + 0.1, 0.5)
    box(s, SILLA_GRANITE, 0.0, sill + size, surface_z(sill + size) - 0.15, 1.65, 0.33, 0.45)
    # The ends of the through stones, at two courses on each side.
    if s.lod == 0:
        for y in (6.1, 7.95):
            r = surface_z(y)
            for sx, sz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                if sz == 1 and y < 7.0:
                    continue
                box(s, SILLA_GRANITE, sx * (r + 0.1), y, sz * (r + 0.1), 0.35 if sx else 0.3, 0.3,
                    0.3 if sx else 0.35)
    # The frame on the top: two long stones along x, two along z over them.
    for z in (-1.3, 1.3):
        box(s, SILLA_GRANITE, 0.0, 8.6, z, 3.06, 0.42, 0.36)
    for x in (-1.3, 1.3):
        box(s, SILLA_GRANITE, x, 9.02, 0.0, 0.36, 0.15, 3.06)
    return s


# ── Gyeongju: the two pagodas of Bulguksa ───────────────────────────────────

BULGUKSA_GRANITE = Finish("Bulguksa granite, weathered", (0.30, 0.28, 0.24), 0.9, family="ashlar")


def _stone_roof(s: Sculpt, width: float, y0: float, steps: int, step: float, step_out: float,
                edge: float, slope: float, seat: float, finish: Finish = BULGUKSA_GRANITE) -> float:
    """A stone pagoda's roof (옥개석): stepped supports under it (옥개받침),
    a thin eave edge whose corners lift a little, a shallow four-sided
    slope, and the seat of the storey above. Returns its top."""
    base = width - 2 * (0.12 + steps * step_out)
    y = y0
    for k in range(steps if s.lod < 2 else 1):
        w = base + 2 * step_out * k if s.lod < 2 else width * 0.8
        h = step if s.lod < 2 else step * steps
        prism(s, finish, rect(w, w), y, y + h, top=False, bottom=k == 0)
        y += h
    prism(s, finish, rect(width, width), y, y + edge, top=False, bottom=True)
    lift = 0.06 * width
    corners = rect(width, width)
    inner = rect(seat, seat)
    if s.lod < 2:
        # The corners of the slope rise a hand's breadth above its sides.
        ring = []
        for (x0, z0), (x1, z1) in zip(corners, corners[1:] + corners[:1]):
            ring += [(x0, z0), ((x0 + x1) * 0.5, (z0 + z1) * 0.5)]
        lowered = [(p, y + edge + (lift if k % 2 == 0 else 0.0)) for k, p in enumerate(ring)]
        mesh = s.mesh(finish)
        top_y = y + edge + slope
        seat_ring = []
        for (x0, z0), (x1, z1) in zip(inner, inner[1:] + inner[:1]):
            seat_ring += [(x0, z0), ((x0 + x1) * 0.5, (z0 + z1) * 0.5)]
        n = len(ring)
        for i in range(n):
            j = (i + 1) % n
            (pa, ya), (pb, yb) = lowered[i], lowered[j]
            a, b = (pa[0], ya, pa[1]), (pb[0], yb, pb[1])
            c, d = (seat_ring[j][0], top_y, seat_ring[j][1]), (seat_ring[i][0], top_y, seat_ring[i][1])
            mesh.add_triangle(a, c, b) if _upward(a, c, b) else mesh.add_triangle(a, b, c)
            mesh.add_triangle(a, d, c) if _upward(a, d, c) else mesh.add_triangle(a, c, d)
        # The edge's lifted corners: close the gap between the flat edge and the slope.
        for k in range(0, n, 2):
            p = ring[k]
            for q in (ring[(k + 1) % n], ring[k - 1]):
                tri = ((p[0], y + edge, p[1]), (q[0], y + edge, q[1]), (p[0], y + edge + lift, p[1]))
                mesh.add_triangle(*_outward(tri, (0.0, y + edge, 0.0)))
        cap(s.mesh(finish), inner, top_y)
        return top_y
    loft(s, finish, [(corners, y + edge), (inner, y + edge + slope)])
    return y + edge + slope


def _upward(a, b, c) -> bool:
    n = ((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
         (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
         (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
    return n[1] > 0


def _outward(tri, centre):
    a, b, c = tri
    n = ((b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
         (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
         (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
    m = tuple((a[k] + b[k] + c[k]) / 3 - centre[k] for k in range(3))
    return (a, b, c) if n[0] * m[0] + n[1] * m[1] + n[2] * m[2] >= 0 else (a, c, b)


def _finial(s: Sculpt, y0: float, top: float, discs: int, base: float, finish: Finish = BULGUKSA_GRANITE,
            octagonal: bool = False) -> None:
    """The finial (상륜부): a square or octagonal dew basin (노반), an
    upturned bowl (복발), a lotus (앙화), stacked discs on a shaft (보륜 or
    보개), and the jewel (보주) on top."""
    sides = 8 if octagonal else 4
    phase = math.pi / 8 if octagonal else math.pi / 4
    if sides == 4:
        prism(s, finish, rect(base, base), y0, y0 + 0.32)
    else:
        prism(s, finish, ngon(base * 0.55, 8, phase=phase), y0, y0 + 0.32)
    y = y0 + 0.32
    if s.lod:
        # From a distance the finial is a point on the pagoda's silhouette.
        spike(s, finish, (0.0, y, 0.0), (0.0, top, 0.0), base * 0.6)
        return
    lathe(s, finish, [(base * 0.42, y), (base * 0.45, y + 0.12), (base * 0.38, y + 0.24), (0.0, y + 0.26)],
          sides=12)
    y += 0.26
    lathe(s, finish, [(0.0, y), (base * 0.25, y), (base * 0.36, y + 0.16), (0.0, y + 0.16)], sides=12)
    y += 0.16
    shaft_top = top - 0.55
    lathe(s, finish, [(0.12, y), (0.10, shaft_top)], sides=8)
    gap = (shaft_top - y - 0.25) / max(1, discs)
    for k in range(discs):
        yk = y + 0.15 + gap * (k + 0.5)
        r = base * (0.42 - 0.03 * k / max(1, discs - 1))
        lathe(s, finish, [(0.0, yk - 0.05), (r, yk - 0.02), (r * 0.9, yk + 0.06), (0.0, yk + 0.07)],
              sides=8 if octagonal else 12, crease=40.0)
    lathe(s, finish, sphere_profile(0.2, shaft_top + 0.2, 6) + [(0.0, top - 0.17)], sides=10)
    lathe(s, finish, sphere_profile(0.13, top - 0.13, 5), sides=8)


def seokgatap() -> Sculpt:
    """Seokgatap, the three-storey stone pagoda of Bulguksa (8th century).

    Published: 10.75 m with its finial, restored in 1973 after Silsangsa's;
    a two-tier base, three storeys, each roof on five stepped supports, the
    roofs' widths in the ratio 8 : 7 : 6 (photogrammetric survey, Journal
    of the Korean Society of Surveying, 1984). Proportioned on the Cultural
    Heritage Administration's frontal photograph (28 October 2009, KOGL
    type 1): the bases' heights, the first storey a tall cube, the upper
    two short. Recipe +x runs along the line of the two pagodas, the axis
    of Daeungjeon (OSM: 80.7 deg); +z is the front, to Jahamun.
    """
    s = Sculpt()
    f = BULGUKSA_GRANITE
    # The paved ground round it (탑구) and the two-tier base.
    prism(s, f, rect(7.2, 7.2), -0.2, 0.05)
    prism(s, f, rect(4.9, 4.9), 0.05, 0.62)
    prism(s, f, rect(5.0, 5.0), 0.62, 0.85)
    prism(s, f, rect(3.9, 3.9), 0.85, 0.93)
    prism(s, f, rect(3.75, 3.75), 0.93, 1.0)
    prism(s, f, rect(3.55, 3.55), 1.0, 2.45)
    if s.lod == 0:
        # The corner and middle posts carved on the upper base's faces.
        for face, size in _ring_faces(rect(3.55, 3.55), 1.0):
            for t in (0.12, size * 0.5 - 0.35, size * 0.5 + 0.35, size - 0.12):
                p = face.at(t, 0.0, -0.03)
                box(s, f, p[0], 1.0, p[2], 0.24 if abs(face.u[0]) > 0.5 else 0.08, 1.45,
                    0.08 if abs(face.u[0]) > 0.5 else 0.24)
    prism(s, f, rect(3.85, 3.85), 2.45, 2.72)
    loft(s, f, [(rect(3.85, 3.85), 2.72), (rect(3.5, 3.5), 2.78)])
    prism(s, f, rect(2.2, 2.2), 2.78, 2.86)
    prism(s, f, rect(2.0, 2.0), 2.86, 2.93)
    # Three storeys: a body stone, then its roof.
    y = 2.93
    for body, height, roof, steps_h in ((1.8, 1.62, 3.0, 0.07), (1.6, 0.6, 2.63, 0.06), (1.3, 0.52, 2.25, 0.055)):
        prism(s, f, rect(body, body), y, y + height)
        y = _stone_roof(s, roof, y + height, 5, steps_h, 0.07, 0.2, 0.2, body * 0.95)
        prism(s, f, rect(body * 0.88, body * 0.88), y, y + 0.07)
        y += 0.07
    _finial(s, y, 10.75, 5, 0.95)
    return s


def _balustrade(s: Sculpt, ring, y0: float, height: float, posts_per_side: int, finish: Finish,
                rail: float = 0.14, post: float = 0.2) -> None:
    """A stone balustrade round a ring: posts at the corners and between,
    a handrail along their tops and a lower rail."""
    ring = positive(ring)
    for i in range(len(ring)):
        a, b = ring[i], ring[(i + 1) % len(ring)]
        for k in range(posts_per_side if s.lod == 0 else 1):
            t = k / posts_per_side
            box(s, finish, a[0] + (b[0] - a[0]) * t, y0, a[1] + (b[1] - a[1]) * t, post, height, post)
        for y in ((y0 + height * 0.78, y0 + height * 0.32) if s.lod == 0 else (y0 + height * 0.78,)):
            beam(s, finish, (a[0], y, a[1]), (b[0], y, b[1]), rail, rail)


def dabotap() -> Sculpt:
    """Dabotap, the "pagoda of many treasures" of Bulguksa (8th century).

    Published: 10.4 m high on a base 7.4 m wide with its four stairs
    (Journal of the Korean Geotechnical Society; Cultural Heritage
    Administration). Proportioned at that height on a photograph from its
    south-east corner (Bernard Gagnon, 6 October 2022, CC0): the base with a
    flight of ten steps on each side and a pair of posts at their feet; four
    square pillars round a central one under stone brackets and a square
    roof; a square balustrade, then an octagonal one round an octagonal
    body; a cup of lotus petals carrying eight bamboo-jointed props under
    the octagonal roof; the finial's octagonal discs. Recipe +x runs along
    the line of the two pagodas, the axis of Daeungjeon (OSM: 80.7 deg);
    +z is the front, to Jahamun.
    """
    s = Sculpt()
    f = BULGUKSA_GRANITE
    prism(s, f, rect(9.0, 9.0), -0.2, 0.05)
    # The base and its four flights of stairs.
    side, top = 4.4, 1.75
    prism(s, f, rect(side, side), 0.05, top)
    prism(s, f, rect(side + 0.3, side + 0.3), top, top + 0.2)
    for tx, tz in ((0.0, 1.0), (0.0, -1.0), (1.0, 0.0), (-1.0, 0.0)):
        _stairs(s, f, tx * side * 0.5, tz * side * 0.5, 1.55, 0.05, top, (tx, tz), tread=0.27)
        # The stair's sloping side slabs and the posts at its foot.
        for sgn in (-1.0, 1.0):
            ox, oz = (sgn * 0.9, 0.0) if tx == 0.0 else (0.0, sgn * 0.9)
            p0 = (tx * side * 0.5 + ox, top + 0.15, tz * side * 0.5 + oz)
            p1 = (tx * (side * 0.5 + 1.55) + ox, 0.35, tz * (side * 0.5 + 1.55) + oz)
            beam(s, f, p0, p1, 0.25, 0.45)
            box(s, f, tx * (side * 0.5 + 2.0) + ox * 1.25, 0.05, tz * (side * 0.5 + 2.0) + oz * 1.25,
                0.42, 1.65, 0.42)
    # Four pillars round a central one, two tiers of stone brackets, the roof.
    y0 = top + 0.2
    for px in (-1.25, 1.25):
        for pz in (-1.25, 1.25):
            box(s, f, px, y0, pz, 0.62, 1.8, 0.62)
    box(s, f, 0.0, y0, 0.0, 0.9, 1.8, 0.9)
    y = y0 + 1.8
    for k, reach in enumerate((3.2, 3.9)):
        for pz in (-1.25, 1.25):
            box(s, f, 0.0, y + k * 0.32, pz, reach, 0.32, 0.5)
        for px in (-1.25, 1.25):
            box(s, f, px, y + k * 0.32, 0.0, 0.5, 0.32, reach)
    y += 0.64
    prism(s, f, rect(4.6, 4.6), y, y + 0.32, bottom=True)
    y += 0.32
    # The square balustrade on the roof, round the octagonal storey.
    _balustrade(s, rect(3.7, 3.7), y, 0.72, 4, f)
    oct_ring = ngon(1.25, 8, phase=math.pi / 8)
    prism(s, f, ngon(1.45, 8, phase=math.pi / 8), y, y + 0.25)
    prism(s, f, oct_ring, y + 0.25, y + 1.0)
    y += 1.0
    prism(s, f, ngon(1.6, 8, phase=math.pi / 8), y, y + 0.15)
    _balustrade(s, ngon(1.5, 8, phase=math.pi / 8), y + 0.15, 0.5, 2, f, rail=0.11, post=0.16)
    prism(s, f, ngon(0.95, 8, phase=math.pi / 8), y + 0.15, y + 0.6)
    y += 0.6
    # The cup of lotus petals.
    petals = 16
    lathe(s, f, [(0.9, y), (1.25, y + 0.25), (1.45, y + 0.55), (0.0, y + 0.55)], sides=petals * 2,
          crease=40.0)
    y += 0.55
    # Eight bamboo-jointed props with spreading capitals under the roof.
    for k in range(8):
        a = math.tau * (k + 0.5) / 8
        x, z = 0.85 * math.cos(a), 0.85 * math.sin(a)
        lathe(s, f, [(0.11, y), (0.11, y + 0.55)], sides=6, cx=x, cz=z)
        if s.lod == 0:
            for yy in (y + 0.18, y + 0.36):
                lathe(s, f, [(0.0, yy - 0.03), (0.14, yy - 0.02), (0.14, yy + 0.02), (0.0, yy + 0.03)],
                      sides=6, cx=x, cz=z)
        box(s, f, 1.05 * math.cos(a), y + 0.55, 1.05 * math.sin(a), 0.45, 0.18, 0.45)
    lathe(s, f, [(0.55, y), (0.5, y + 0.73)], sides=8)
    y += 0.73
    # The octagonal roof: a thin edge, then a slope to the finial's seat.
    edge = ngon(2.0, 8, phase=math.pi / 8)
    prism(s, f, edge, y, y + 0.16, top=False, bottom=True)
    loft(s, f, [(edge, y + 0.16), (ngon(0.55, 8, phase=math.pi / 8), y + 0.5)])
    y += 0.5
    _finial(s, y, 10.4, 4, 0.8, octagonal=True)
    return s


# ── Pyongyang: the Ryugyong Hotel ───────────────────────────────────────────

RYUGYONG_GLASS = Finish("Blue-grey reflective glass", (0.16, 0.18, 0.21), 0.2, metallic=0.5)
RYUGYONG_BAND = Finish("Aluminium spandrel bands", (0.27, 0.28, 0.29), 0.35, metallic=0.6)
PODIUM = Finish("Rendered concrete podium", (0.27, 0.26, 0.24), 0.9, family="concrete_solid")

# The podium round the tower's foot (OSM way 407995274) in the recipe frame.
_RYUGYONG_PODIUM = ((-55.34, 65.32), (-87.94, 122.43), (-39.36, 149.9), (-6.77, 92.78),
                    (40.98, 119.79), (54.06, 127.19), (57.53, 125.19), (82.58, 109.19),
                    (86.04, 107.19), (86.07, 92.27), (86.09, 83.58), (86.15, 40.28),
                    (141.84, 40.54), (141.93, -13.43), (86.26, -13.69), (86.31, -43.77),
                    (136.95, -72.89), (137.0, -90.33), (149.53, -97.32), (149.77, -122.17),
                    (137.09, -129.64), (137.11, -137.11), (125.67, -144.48), (96.07, -127.46),
                    (42.4, -158.4), (28.35, -150.32), (27.68, -88.26), (-8.59, -67.41),
                    (-21.79, -89.99), (-24.69, -93.93), (-28.33, -97.2), (-32.59, -99.62),
                    (-37.26, -101.13), (-42.14, -101.63), (-47.02, -101.13), (-51.68, -99.62),
                    (-55.91, -97.18), (-59.55, -93.93), (-62.42, -89.97), (-64.4, -85.52),
                    (-65.4, -80.76), (-65.38, -75.89), (-64.35, -71.12), (-62.34, -66.66),
                    (-49.14, -44.08), (-85.46, -23.2), (-139.08, -54.03), (-152.79, -46.15),
                    (-153.13, 15.73), (-184.06, 33.52), (-183.94, 47.05), (-179.39, 49.68),
                    (-179.54, 65.54), (-158.01, 78.24), (-143.74, 70.27), (-127.26, 79.79),
                    (-77.51, 52.78))


def ryugyong_hotel() -> Sculpt:
    """The Ryugyong Hotel, Pyongyang (1987-1992, clad in glass in 2011).

    Published: 330 m; three wings, each 100 m long and 18 m wide, their ends
    sloping at 75 deg and stepped once, meeting at the top under a truncated
    cone 40 m wide of eight floors meant to turn, then six static floors
    (Wikipedia; Koryo Group). Proportioned on two photographs of 13 October
    2018 (Christophe95, CC BY-SA 4.0), from the south-east and from the
    Pothonggang canal: the dark strip down each wing's end, the
    bands of the cone, the narrow crown and its spike. The podium is the
    building's OSM outline (way 407995274), three-fold like the tower; the
    tower stands on its centre and its wings follow the outline's three
    lobes. Recipe +x points along one wing (77.5 deg); the others are at 120
    and 240 deg.
    """
    s = Sculpt()
    slope = 1.0 / math.tan(math.radians(75.0))
    half = 9.0
    prism(s, PODIUM, _RYUGYONG_PODIUM, -3.0, 10.0)

    def reach(y: float) -> float:
        # The one step, a third of the way up, sets the end back two metres.
        return 100.0 - slope * y - (2.0 if y >= 110.0 else 0.0)

    levels = [0.0, 110.0, 110.0, 290.0]
    for k in range(3):
        a = math.tau * k / 3
        ux, uz = math.cos(a), math.sin(a)
        vx, vz = -uz, ux

        def ring(y: float, s_in: float = -6.0):
            far = reach(y)
            return [(ux * s_in + vx * half, uz * s_in + vz * half),
                    (ux * s_in - vx * half, uz * s_in - vz * half),
                    (ux * far - vx * half, uz * far - vz * half),
                    (ux * far + vx * half, uz * far + vz * half)]
        loft(s, RYUGYONG_GLASS, [(ring(-2.0), -2.0), (ring(109.9), 109.9)])
        loft(s, RYUGYONG_GLASS, [(ring(110.0), 110.0), (ring(290.0), 290.0)])
        # The step's ledge, facing up.
        cap(s.mesh(RYUGYONG_GLASS), [(ux * reach(109.9) - vx * half, uz * reach(109.9) - vz * half),
                                     (ux * reach(109.9) + vx * half, uz * reach(109.9) + vz * half),
                                     (ux * reach(110.0) + vx * half, uz * reach(110.0) + vz * half),
                                     (ux * reach(110.0) - vx * half, uz * reach(110.0) - vz * half)], 110.0)
        if s.lod < 2:
            # The dark strip down the middle of the wing's end.
            for y0, y1 in ((0.0, 109.0), (111.0, 285.0)):
                p0, p1 = reach(y0) + 0.25, reach(y1) + 0.25
                strip = [(ux * p0 + vx * 2.2, y0, uz * p0 + vz * 2.2), (ux * p0 - vx * 2.2, y0, uz * p0 - vz * 2.2),
                         (ux * p1 - vx * 2.2, y1, uz * p1 - vz * 2.2), (ux * p1 + vx * 2.2, y1, uz * p1 + vz * 2.2)]
                mesh = s.mesh(DARK_GLASS)
                tri = _outward((strip[0], strip[1], strip[2]), (0.0, (y0 + y1) * 0.5, 0.0))
                mesh.add_triangle(*tri)
                tri = _outward((strip[0], strip[2], strip[3]), (0.0, (y0 + y1) * 0.5, 0.0))
                mesh.add_triangle(*tri)
    # The cone of the turning floors, banded, then the static crown and spike.
    bands = []
    y = 262.0
    for k in range(8):
        bands += [(y, y + 3.2, RYUGYONG_GLASS), (y + 3.2, y + 4.4, RYUGYONG_BAND)]
        y += 4.4
    profile = [(21.0 - 4.0 * (b[0] - 262.0) / 35.2, b[0]) for b in bands] + [(17.0, y)]
    lathe(s, RYUGYONG_GLASS, profile + [(13.0, y)], sides=36, crease=30.0,
          pattern=lambda j, i: bands[j][2] if j < len(bands) else RYUGYONG_BAND)
    lathe(s, RYUGYONG_GLASS, [(13.0, y), (8.5, 317.0), (5.0, 317.0), (2.2, 324.0), (0.0, 324.0)], sides=24,
          crease=30.0)
    spike(s, RYUGYONG_BAND, (0.0, 324.0, 0.0), (0.0, 330.0, 0.0), 1.6)
    return s


# ── Pyongyang: the Tower of the Juche Idea ──────────────────────────────────

JUCHE_GRANITE = Finish("White granite blocks", (0.33, 0.33, 0.31), 0.8, family="ashlar")
TORCH_GLASS = Finish("Torch of red glass and steel", (0.40, 0.12, 0.06), 0.4)


def _notched_square(half: float, notch: float) -> list[tuple[float, float]]:
    """A square whose four corners are cut back square, `notch` each way:
    the plan of a shaft with recessed corner piers."""
    h, n = half, half - notch
    return positive([(-n, -h), (n, -h), (n, -n), (h, -n), (h, n), (n, n), (n, h), (-n, h),
                     (-n, n), (-h, n), (-h, -n), (-n, -n)])


# The shaft's tiers as OSM's survey of the tower stacks them (ways
# 257758155-257758159 and 1229704048-1229704079): (top, half-width), each
# tier standing back from the one below at its ledge.
_JUCHE_TIERS = ((15.0, 10.2), (26.0, 9.8), (36.0, 9.5), (45.75, 9.0), (54.75, 8.7), (63.5, 8.3),
                (72.0, 8.0), (80.0, 7.7), (87.5, 7.4), (94.5, 7.1), (101.25, 6.8), (107.75, 6.5),
                (114.0, 6.1), (120.0, 5.8), (125.75, 5.5), (131.25, 5.2), (136.25, 4.9), (144.75, 4.6))
STATUE_BRONZE = Finish("Bronze statuary, warm patina", (0.17, 0.10, 0.07), 0.5, metallic=0.6)


def _figure(s: Sculpt, x: float, z: float, y0: float, height: float, raised: tuple, skirt: bool = False,
            lean: float = 0.0) -> tuple:
    """A standing figure of `height` metres in bronze, facing +z, one arm
    raised to the hand at `raised` (absolute); returns the hand."""
    f = STATUE_BRONZE
    k = height / 19.0
    hip, chest, neck = y0 + 9.0 * k, y0 + 15.5 * k, y0 + 16.4 * k
    if skirt:
        lathe(s, f, [(2.7 * k, y0), (2.2 * k, y0 + 5.0 * k), (1.7 * k, hip), (0.0, hip)], sides=12,
              cx=x, cz=z)
    else:
        for side in (-1.0, 1.0):
            tube(s, f, [(x + side * 1.05 * k, y0, z + 0.3 * k), (x + side * 0.85 * k, y0 + 4.5 * k, z),
                        (x + side * 0.75 * k, hip, z)], [0.75 * k, 0.65 * k, 0.8 * k], sides=8)
    tube(s, f, [(x, hip - 0.4 * k, z), (x + lean, chest, z), (x + lean, neck, z)],
         [1.85 * k, 2.15 * k, 0.75 * k], sides=10, squash=0.62)
    ellipsoid(s, f, (x + lean, neck + 1.2 * k, z), (0.95 * k, 1.25 * k, 1.05 * k), rings=6, sides=10)
    shoulder_up = (x + lean + (1.0 if raised[0] > x else -1.0) * 1.7 * k, chest, z)
    shoulder_down = (x + lean - (1.0 if raised[0] > x else -1.0) * 1.7 * k, chest, z)
    tube(s, f, [shoulder_up, ((shoulder_up[0] + raised[0]) * 0.5, (chest + raised[1]) * 0.5 + 0.6 * k,
                              (z + raised[2]) * 0.5), raised], [0.55 * k, 0.5 * k, 0.5 * k], sides=8)
    tube(s, f, [shoulder_down, (shoulder_down[0] - 0.2 * k, chest - 3.2 * k, z + 0.3 * k),
                (shoulder_down[0] - 0.1 * k, hip, z + 0.6 * k)], [0.5 * k, 0.45 * k, 0.45 * k], sides=8)
    return raised


def juche_tower() -> Sculpt:
    """The Tower of the Juche Idea, Pyongyang (1982), on the Taedong's east bank.

    Measured: OSM's survey of the tower (ways 257758155-257758159 and
    1229704042-1229704079) gives its eighteen tiers, each standing back at
    its ledge, from 20.4 m across at the foot to 9.2 m at 144.75 m; the
    gilded neck and the red torch to 170 m; the plinth (way 31647011), 49.6 m
    square and 5 m high; the bronze group of a worker, a peasant woman and
    a working intellectual, 30 m high, 48 m in front of the tower (way
    594906119). Published: 170 m, the torch 20 m (Wikipedia). Proportioned
    on a photograph from its foot (Bjørn Christian Tørrissen, 17 March
    2014, CC BY-SA 3.0): the corners of every tier cut back into piers, the
    flame's tongues, the three figures holding up a hammer, a sickle and a
    brush. Recipe +z faces the river and Kim Il-sung Square to the west-
    north-west; +x runs at 193.1 deg.
    """
    s = Sculpt()
    f = JUCHE_GRANITE
    # The plinth, with a broad flight on the river side.
    prism(s, f, rect(49.6, 49.6), -2.0, 5.0)
    _stairs(s, f, 0.0, 24.8, 24.0, 0.0, 5.0, (0.0, 1.0), tread=0.36)
    # The eighteen tiers, their corners cut back into piers.
    y = 5.0
    for top, half in _JUCHE_TIERS:
        prism(s, f, _notched_square(half, 0.22 * half), y, top)
        y = top
    # The gilded neck and the torch: tongues of red glass twisting up.
    lathe(s, GILT, [(2.9, 144.75), (2.9, 148.75), (3.5, 148.75), (3.5, 151.75), (4.2, 151.75)], sides=24,
          crease=30.0)
    lathe(s, TORCH_GLASS, [(4.2, 151.75), (4.5, 152.75), (4.8, 153.75), (5.0, 155.75), (5.0, 157.75),
                           (4.3, 161.0), (3.0, 164.5), (1.5, 167.5), (0.0, 170.0)], sides=24, crease=60.0,
          flutes=8, flute_depth=0.28, twist=0.05)
    # The bronze group on its pedestal, its three tools crossed at the top.
    gz = 48.2
    prism(s, f, rect(17.0, 11.0, 0.0, gz), -1.0, 1.2)
    prism(s, PARTY_GRANITE, rect(14.0, 8.5, 0.0, gz), 1.2, 5.0)
    top = 5.0 + 25.0
    hand_w = _figure(s, 0.0, gz + 0.8, 5.0, 19.5, (0.3, 26.5, gz + 0.3), lean=0.0)
    hand_i = _figure(s, -4.6, gz - 0.6, 5.0, 18.8, (-1.2, 25.8, gz - 0.2))
    hand_p = _figure(s, 4.4, gz - 0.9, 5.0, 17.6, (1.4, 25.4, gz - 0.4), skirt=True)
    if s.lod < 2:
        # The hammer (the worker), the brush (the intellectual), the sickle.
        tube(s, STATUE_BRONZE, [hand_w, (hand_w[0] - 0.4, top - 2.0, hand_w[2])], [0.3, 0.3], sides=6)
        box(s, STATUE_BRONZE, hand_w[0] - 0.4, top - 2.0, hand_w[2], 1.2, 1.4, 3.6)
        tube(s, STATUE_BRONZE, [hand_i, (hand_i[0] + 0.6, top, hand_i[2])], [0.28, 0.28], sides=6)
        spike(s, STATUE_BRONZE, (hand_i[0] + 0.6, top, hand_i[2]), (hand_i[0] + 0.7, top + 1.8, hand_i[2]), 0.7)
        blade = [(-0.3, 0.0), (0.3, 0.0), (0.4, 2.4), (-0.6, 3.8), (-2.4, 3.6), (-3.4, 2.4), (-2.2, 2.8),
                 (-0.9, 2.6)]
        slab(s, STATUE_BRONZE, blade, (hand_p[0] + 0.3, hand_p[1], hand_p[2]), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0),
             0.35)
    else:
        spike(s, STATUE_BRONZE, (0.0, 22.0, gz), (0.0, top, gz), 5.0)
    return s


# ── Pyongyang: the Arch of Triumph ──────────────────────────────────────────

ARCH_BRONZE = Finish("Bronze reliefs, dark patina", (0.12, 0.10, 0.08), 0.5, metallic=0.6)


def arch_of_triumph_pyongyang() -> Sculpt:
    """The Arch of Triumph (개선문), Pyongyang (1982), at the foot of Moranbong.

    Published: 60 m high and 50 m wide, of white granite, its arches 27 m
    high (Wikipedia). OSM's parts give the rest (ways 104308581 and
    369975890-369975903): the roof's overhang 65 x 48 m from 45 to 50 m,
    then two tiers, 50 x 45 m to 55 m and 44 x 37 m to 60 m; four piers,
    which the roof hides from the imagery they were traced on, are placed
    by the photographs instead. Proportioned on a photograph of the south
    front (Uwe Brodrecht, 9 October 2015, CC BY-SA 2.0): the main arch 17.5
    m wide, two pilasters on each pier with the bronze reliefs between,
    the entablature, the attic's inscription and the bracketed cornice; the
    side arches 13 m wide and 20 m high. Recipe +x runs along the main
    fronts (OSM: 90.1 deg); +z is the south front.
    """
    s = Sculpt()
    f = JUCHE_GRANITE
    W, D, top = 25.0, 19.0, 40.0
    ax, az = 8.75, 6.5
    # Four piers on their plinths.
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            cx, cz = sx * (ax + W) * 0.5, sz * (az + D) * 0.5
            prism(s, f, rect(W - ax + 1.2, D - az + 1.2, cx, cz), -1.0, 1.5)
            prism(s, f, rect(W - ax, D - az, cx, cz), 1.5, top)
    # The walls over the passages, pierced by the arches right through.
    for sz in (-1.0, 1.0):
        face = Face((-ax * sz, sz * D), (sz, 0.0), 0.0)
        panel(s, f, face, 0.0, 2 * ax, 18.25, top, [Opening(0.0, 2 * ax, 18.25, 18.25, ax, 12)],
              depth=D - az, through=True)
    for sx in (-1.0, 1.0):
        face = Face((sx * W, sx * az), (0.0, -sx), 0.0)
        panel(s, f, face, 0.0, 2 * az, 13.5, top, [Opening(0.0, 2 * az, 13.5, 13.5, az, 10)],
              depth=W - ax, through=True)
    # The crossing's vault, and the roof of the body.
    prism(s, f, rect(2 * ax, 2 * az), 27.0, top, bottom=True, walls=False)
    prism(s, f, rect(2 * W, 2 * D), top, top + 0.01, top=True, walls=False)
    # The bracketed cornice, the overhanging roof and its two tiers.
    prism(s, f, rect(2 * W + 1.6, 2 * D + 1.6), top, 45.0, bottom=True)
    if s.lod == 0:
        for face, size in _ring_faces(rect(2 * W + 1.6, 2 * D + 1.6), top):
            count = int(size / 2.2)
            panel(s, f, face, 0.0, size, 0.6, 4.4,
                  arcade(size, count, 0.6, 3.6, size / count * 0.45, rise=0.0), depth=0.5,
                  recess=SHADOW)
    loft(s, f, [(rect(2 * W + 3.0, 2 * D + 3.0), 45.0), (rect(65.0, 48.0, -0.7, 0.25), 47.2)], top=False)
    prism(s, f, rect(65.0, 48.0, -0.7, 0.25), 47.2, 50.0)
    prism(s, f, rect(50.0, 45.3), 50.0, 55.0)
    prism(s, f, rect(43.8, 37.1), 55.0, 60.0)
    # The fronts: two pilasters on each pier, the reliefs between, the
    # entablature, the attic's inscription.
    for sz in (-1.0, 1.0):
        zf = sz * D
        for sx in (-1.0, 1.0):
            for x in (11.3, 22.5):
                box(s, f, sx * x, 1.5, zf + sz * 0.45, 2.4, 29.5, 0.9)
                box(s, f, sx * x, 31.0, zf + sz * 0.6, 3.2, 2.0, 1.2)
            box(s, ARCH_BRONZE, sx * 16.9, 3.5, zf + sz * 0.3, 5.2, 10.5, 0.6)
        box(s, f, 0.0, 33.0, zf + sz * 0.5, 2 * W, 2.5, 1.0)
        box(s, SHADOW, 0.0, 36.5, zf + sz * 0.1, 14.0, 3.0, 0.2)
    return s


# ── Pyongyang: Taedongmun ───────────────────────────────────────────────────

def taedongmun() -> Sculpt:
    """Taedongmun, the east gate of old Pyongyang on the Taedong (1635).

    Measured: the lower roof is OSM's outline (way 398135432), 25.4 x 14.4 m
    from eave to eave, its long side at 13.0 deg. Proportioned on a frontal
    photograph (David Stanley, 8 October 2010, CC BY 2.0) at that width:
    the stone base 29.3 m wide and 6.3 m high, pierced by one round-headed
    passage 4 m wide, under a brick parapet with loopholes; a lower storey
    of three bays, the middle one wider, its eaves at 11.7 m under a skirt
    roof; a short upper storey and a hip-gable roof (팔작) whose ridge is
    17.1 m up.
    Recipe +x runs along the gate; +z is its outer front, to the river.
    """
    s = Sculpt()
    base_top = 6.3
    width, depth = 29.3, 16.0
    prism(s, GRANITE_ROUGH, rect(width + 0.8, depth + 0.8), -2.0, 0.4)
    prism(s, GRANITE_ROUGH, rect(width, depth), 0.4, base_top, walls=False)
    front = Face((-width * 0.5, depth * 0.5), (1.0, 0.0), 0.4)
    panel(s, GRANITE_ROUGH, front, 0.0, width, 0.0, base_top - 0.4,
          [Opening(width * 0.5 - 2.0, width * 0.5 + 2.0, 0.0, 2.0, 2.0, 10)], depth=depth, through=True,
          recess=SHADOW)
    for sign in (-1.0, 1.0):
        side = Face((sign * width * 0.5, sign * depth * 0.5), (0.0, -sign), 0.4)
        panel(s, GRANITE_ROUGH, side, 0.0, depth, 0.0, base_top - 0.4)
    _parapet(s, width, depth, base_top, 1.4, panels=False, holes=2.0)
    _two_roofed_gate(s, 0.0, 0.0, base_top, (16.9, 9.2), (15.0, 7.4), 11.7, 14.3, 17.1, (3.0, 3.1), 0.9,
                     kind="hip-gable", bays=(1.0, 1.6, 1.0), sets=1.2)
    return s


# ── Pyongyang: the Monument to Party Founding ───────────────────────────────

PARTY_GRANITE = Finish("Grey granite cladding", (0.29, 0.29, 0.28), 0.85, family="ashlar")


def _fist(s: Sculpt, cx: float, cz: float, y0: float, grip: float) -> float:
    """A forearm in its sleeve rising from (cx, cz), and the fist closed
    round a shaft at `grip`; returns the top of the fist."""
    f = PARTY_GRANITE
    loft(s, f, [(rect(12.0, 9.5, cx, cz), y0), (rect(9.0, 7.6, cx, cz), y0 + 9.0),
                (rect(7.0, 6.8, cx, cz), grip - 7.0)])
    prism(s, f, rect(8.2, 7.6, cx, cz), grip - 7.0, grip)
    if s.lod == 0:
        # The four knuckles across the front of the fist.
        for k in range(4):
            box(s, f, cx - 0.9, grip - 1.6 - k * 1.55, cz, 8.6, 1.2, 7.0)
    return grip


def party_founding_monument() -> Sculpt:
    """The Monument to Party Founding, Pyongyang (1995).

    Published: 50 m high, three fists holding a hammer, a writing brush and
    a sickle inside a belt 50 m across inscribed with the Party's slogans
    (Wikipedia). OSM's survey of its parts (ways 1066389705-1066389744)
    places them: the belt 49.5 m across with a court 42.6 m across inside,
    the hammer's fist to the north-west, the sickle's to the south-west and
    the brush's to the east, each on its own base. Proportioned on a photo-
    graph from the west (Bjørn Christian Tørrissen, 17 March 2014,
    CC BY-SA 3.0): the belt 9 m high on a 3 m base reached by a flight of
    steps, the sleeves flaring at their feet, the fists at about 30 m, the
    hammer's head and the sickle's blade at the top. Recipe +x is east; the
    front, with its steps, faces west (-x).
    """
    s = Sculpt()
    f = PARTY_GRANITE
    # The base, its steps on the west, and the inscribed belt.
    lathe(s, f, [(25.6, -1.0), (25.6, 3.0), (0.0, 3.0)], sides=48, crease=30.0)
    _stairs(s, f, -25.0, 0.0, 14.0, 0.0, 3.0, (-1.0, 0.0), tread=0.34)
    lathe(s, f, [(24.9, 3.0), (24.9, 12.0), (21.3, 12.0), (21.3, 3.0)], sides=48, crease=30.0)
    if s.lod < 2:
        lathe(s, GILT, [(25.0, 7.0), (25.0, 8.2)], sides=48)
    # The hammer (north-west), the sickle (south-west), the brush (east).
    for cx, cz in ((-4.0, -9.35), (-7.4, 7.95)):
        _fist(s, cx, cz, 3.0, 30.5)
        prism(s, f, rect(4.4, 4.4, cx, cz), 30.5, 44.0)
    hx, hz = -4.0, -9.35
    prism(s, f, rect(5.2, 11.0, hx, hz), 43.6, 50.5)
    # The sickle's blade hooks over toward the brush, in the plane of the
    # belt's diameter through its fist.
    sx, sz = -7.4, 7.95
    blade = [(-2.2, 44.0), (2.2, 44.0), (2.6, 47.0), (1.4, 49.4), (-1.6, 50.0), (-4.6, 49.3),
             (-6.7, 47.3), (-7.6, 44.6), (-5.9, 46.2), (-3.9, 47.5), (-1.6, 47.8), (-0.4, 47.0),
             (-0.8, 45.5)]
    slab(s, f, blade, (sx, 0.0, sz), (0.0, 0.0, 1.0), (0.0, 1.0, 0.0), 4.4)
    bx, bz = 10.0, 2.4
    _fist(s, bx, bz, 3.0, 26.0)
    prism(s, f, rect(4.0, 4.0, bx, bz), 26.0, 41.0)
    loft(s, f, [(rect(4.6, 4.6, bx, bz), 41.0), (rect(4.0, 4.0, bx, bz), 45.0),
                ([(bx, bz)] * 4, 50.0)])
    return s


# ── Suwon: Paldalmun ────────────────────────────────────────────────────────

def paldalmun() -> Sculpt:
    """Paldalmun, the south gate of Hwaseong fortress in Suwon (1796).

    Measured: the gate's stone base is OSM's outline (way 1024560873), 26.2
    x 12.1 m, its long side at 89.1 deg. Published: five bays by two in two
    storeys under hipped roofs (우진각), a half-moon wall (옹성) of brick in
    front with its own arched gate in the middle (Encyclopedia of Korean
    Culture; UNESCO). The ongseong is OSM's too (ways 1024560883-1024560888):
    39 m across, reaching 22 m in front of the gate, its gate a block 10 x
    6 m pierced by a passage 3.8 m wide. Proportioned on a photograph of
    the south front (Mobius6, 29 September 2024, CC BY-SA 4.0): the brick
    ongseong 6.5 m high to its crenellations, its arch framed in granite;
    the pavilion's eaves at 10.9 and 15.4 m, the ridge at 19 m. Recipe +x
    runs along the gate (east); +z is the front, to the south.
    """
    s = Sculpt()
    base_top, width, depth = 6.4, 26.2, 12.1
    prism(s, GRANITE_ROUGH, rect(width + 0.6, depth + 0.6), -2.0, 0.6)
    prism(s, GRANITE_ROUGH, rect(width, depth), 0.6, base_top, walls=False)
    front = Face((-width * 0.5, depth * 0.5), (1.0, 0.0), 0.6)
    panel(s, GRANITE_ROUGH, front, 0.0, width, 0.0, base_top - 0.6,
          [Opening(width * 0.5 - 2.3, width * 0.5 + 2.3, 0.0, 2.6, 2.3, 10)], depth=depth, through=True,
          recess=SHADOW)
    for sign in (-1.0, 1.0):
        side = Face((sign * width * 0.5, sign * depth * 0.5), (0.0, -sign), 0.6)
        panel(s, GRANITE_ROUGH, side, 0.0, depth, 0.0, base_top - 0.6)
        _sloped_wall(s, sign * width * 0.5, sign * (width * 0.5 + 11.0), 0.0, 6.0, base_top - 0.4, 5.6)
    _parapet(s, width, depth, base_top, 1.2, panels=False, holes=1.9)
    _two_roofed_gate(s, 0.0, 0.0, base_top, (21.0, 8.6), (18.8, 6.8), 10.9, 15.4, 19.0, (3.2, 3.4), 1.0)
    # The ongseong: a half ring of brick in front of the gate, crenellated,
    # and at its front its own gate, a block pierced by an arch in granite.
    zc, rx, rz, thick, wall_h = depth * 0.5, 19.6, 22.0, 2.4, 5.2
    gate_half = 5.0
    open_angle = math.acos(gate_half / rx)
    n = 10 if s.lod == 0 else 5

    def at(shrink: float, a: float):
        return ((rx - shrink) * math.cos(a), zc + (rz - shrink) * math.sin(a))

    for a0, a1 in ((0.0, open_angle), (math.pi - open_angle, math.pi)):
        angles = [a0 + (a1 - a0) * k / n for k in range(n + 1)]
        for k in range(n):
            quad = [at(0.0, angles[k]), at(0.0, angles[k + 1]), at(thick, angles[k + 1]), at(thick, angles[k])]
            prism(s, PARAPET, quad, -1.5, wall_h)
            lip = [at(0.0, angles[k]), at(0.0, angles[k + 1]), at(0.7, angles[k + 1]), at(0.7, angles[k])]
            prism(s, PARAPET, lip, wall_h, wall_h + 1.3)
    g0, g1 = 23.1, 29.2
    prism(s, PARAPET, rect(2 * gate_half, g1 - g0, 0.0, (g0 + g1) * 0.5), wall_h, wall_h + 1.3)
    gate = Face((-gate_half, g1), (1.0, 0.0), -1.5)
    panel(s, PARAPET, gate, 0.0, 2 * gate_half, 0.0, wall_h + 1.5,
          [Opening(gate_half - 1.9, gate_half + 1.9, 1.5, 4.1, 1.9, 10)], depth=g1 - g0, through=True)
    for sign in (-1.0, 1.0):
        side = Face((sign * gate_half, (g0 + g1) * 0.5 + sign * (g1 - g0) * 0.5), (0.0, -sign), -1.5)
        panel(s, PARAPET, side, 0.0, g1 - g0, 0.0, wall_h + 1.5)
    prism(s, PARAPET, rect(2 * gate_half, g1 - g0, 0.0, (g0 + g1) * 0.5), wall_h, wall_h + 0.01, walls=False)
    if s.lod < 2:
        # The granite frame of the arch, proud of the brick on the outer face.
        frame = Face((-2.6, g1 + 0.25), (1.0, 0.0), -1.5)
        panel(s, GRANITE_ROUGH, frame, 0.0, 5.2, 0.0, 1.5 + 4.1 + 1.9 + 0.7,
              [Opening(0.7, 4.5, 1.5, 4.1, 1.9, 10)], depth=0.25, through=True)
    return s
