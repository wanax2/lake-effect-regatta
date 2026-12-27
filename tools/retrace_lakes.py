#!/usr/bin/env python3
"""Redraw the shorelines of inland lakes in data/world.json from the Copernicus GLO-30 water-body mask (1 arc-second).
The rings these lakes came with are coarse outlines (50-130 points) that sit up to 2 km off the real shore: the club
at Lake George had its docks in mid-lake, and a fifth of Keuka Lake's water lay on what the elevation model shows as
hillside. For each lake listed below: the largest water body of the mask inside its box is traced (islands kept),
the lake's rings are replaced, the 1 km distance grid is recomputed round it, and its venues get a launch point in
clear water with the heading out. Lakes with charted depths (Cayuga, Seneca, Oneida, the Great Lakes) are left alone:
there the charts already decide what is water.
usage: retrace_lakes.py <cache dir with Copernicus_DSM_COG_10_..._DEM_WBM.tif> <data dir> [preview.png]
Data: Copernicus DEM GLO-30 (c) DLR e.V. 2010-2014 and (c) Airbus Defence and Space GmbH 2014-2018, provided under
COPERNICUS by the European Union and ESA."""
import sys, os, json, math, base64
import numpy as np, tifffile, cv2
from shapely.geometry import Polygon, Point
from shapely.ops import unary_union
from shapely.strtree import STRtree

LAKES = {   # name: (tile lat, tile lon, box lat0, lat1, lon0, lon1)
    'Lake George': (43, -74, 43.40, 43.86, -73.78, -73.40),
    'Keuka Lake': (42, -78, 42.38, 42.68, -77.26, -76.98),
    'Canandaigua Lake': (42, -78, 42.60, 42.90, -77.40, -77.22),
    'Skaneateles Lake': (42, -77, 42.74, 42.96, -76.46, -76.22),
    'Owasco Lake': (42, -77, 42.74, 42.92, -76.58, -76.44),
    'Chautauqua Lake': (42, -80, 42.08, 42.27, -79.52, -79.24),
}
CACHE, DATA = sys.argv[1], sys.argv[2]
PREVIEW = sys.argv[3] if len(sys.argv) > 3 else None
WP = os.path.join(DATA, 'world.json'); W = json.load(open(WP))
lat0, lon0, kx, kz = W['lat0'], W['lon0'], W['kx'], W['kz']
def xz(lon, lat): return (lon - lon0) * kx, -(lat - lat0) * kz
UP = 4
def trace(name):
    la_t, lo_t, a0, a1, o0, o1 = LAKES[name]
    nm = 'Copernicus_DSM_COG_10_%s%02d_00_%s%03d_00_DEM' % ('N' if la_t >= 0 else 'S', abs(la_t), 'E' if lo_t >= 0 else 'W', abs(lo_t))
    wbm = tifffile.imread(os.path.join(CACHE, nm + '_WBM.tif')); NY, NX = wbm.shape
    r0, r1, c0, c1 = int(round((la_t + 1 - a1) * NY)), int(round((la_t + 1 - a0) * NY)), int(round((o0 - lo_t) * NX)), int(round((o1 - lo_t) * NX))
    m = (wbm[r0:r1, c0:c1] > 0).astype(np.uint8)
    n, lab, st, _ = cv2.connectedComponentsWithStats(m, connectivity=4)
    k = 1 + int(np.argmax(st[1:, cv2.CC_STAT_AREA])); lake = (lab == k).astype(np.float32)
    up = cv2.GaussianBlur(cv2.resize(lake, None, fx=UP, fy=UP, interpolation=cv2.INTER_CUBIC), (0, 0), 1.3)
    cs, hier = cv2.findContours((up > 0.5).astype(np.uint8), cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE)
    latN, lonW = la_t + 1 - r0 / NY, lo_t + c0 / NX
    def ring(c):
        c = cv2.approxPolyDP(c, 0.8, True).reshape(-1, 2).astype(np.float64)
        if len(c) < 4: return None
        return [xz(lonW + (x + 0.5) / UP / NX, latN - (y + 0.5) / UP / NY) for x, y in c]
    def area(r): r = np.array(r); return 0.5 * float(np.sum(r[:, 0] * np.roll(r[:, 1], -1) - np.roll(r[:, 0], -1) * r[:, 1]))
    outer = None; holes = []
    for i, c in enumerate(cs):
        r = ring(c)
        if r is None: continue
        if hier[0][i][3] < 0:
            if outer is None or abs(area(r)) > abs(area(outer)): outer = r; oi = i
    for i, c in enumerate(cs):
        if hier[0][i][3] == oi:
            r = ring(c)
            if r is not None and abs(area(r)) >= 1500: holes.append(r if area(r) < 0 else r[::-1])   # islands run the other way
    if area(outer) < 0: outer = outer[::-1]
    return outer, holes, area(outer) / 1e6

done = {}
for li, L in enumerate(W['lakes']):
    if L['name'] not in LAKES: continue
    outer, holes, a = trace(L['name'])
    old = L['area_km2']; L['rings'] = [[[int(round(x)), int(round(z))] for x, z in r] for r in [outer] + holes]; L['area_km2'] = round(a - sum(abs(Polygon(h).area) for h in holes) / 1e6, 1)
    done[li] = Polygon(outer, holes).buffer(0)
    print('%-18s %5.1f km2 (was %5.1f), %4d points, %d islands' % (L['name'], L['area_km2'], old, len(outer), len(holes)))

# ---- the 1 km grid: signed distance to the nearest shore (+ on water) and the nearest lake, round each redrawn lake
g = W['grid']; NXg, NZg, CELL = g['nx'], g['nz'], g['cell']
sdf = np.frombuffer(base64.b64decode(g['b64']), dtype='<i2').reshape(NZg, NXg).copy()
lkg = np.frombuffer(base64.b64decode(g['lake']), dtype=np.uint8).reshape(NZg, NXg).copy()
polys = []
for li, L in enumerate(W['lakes']):
    rs = [[(p[0], p[1]) for p in r] for r in L['rings']]
    ar = lambda r: 0.5 * sum(r[i][0] * r[(i + 1) % len(r)][1] - r[(i + 1) % len(r)][0] * r[i][1] for i in range(len(r)))
    outs = [r for r in rs if ar(r) > 0]; ins = [r for r in rs if ar(r) <= 0]
    for o in outs:
        po = Polygon(o).buffer(0); polys.append((li, po.difference(unary_union([Polygon(h).buffer(0) for h in ins])) if ins else po))
tree = STRtree([p.boundary for _, p in polys]); changed = 0; worst = 0
for li, pg in done.items():
    x0, z0, x1, z1 = pg.bounds
    for j in range(max(0, int((z0 - g['z0']) / CELL) - 34), min(NZg, int((z1 - g['z0']) / CELL) + 36)):
        for i in range(max(0, int((x0 - g['x0']) / CELL) - 34), min(NXg, int((x1 - g['x0']) / CELL) + 36)):
            pt = Point(g['x0'] + i * CELL, g['z0'] + j * CELL)
            k = tree.nearest(pt); d = polys[k][1].boundary.distance(pt)
            inside = any(p.contains(pt) for _, p in polys if p.bounds[0] <= pt.x <= p.bounds[2] and p.bounds[1] <= pt.y <= p.bounds[3])
            v = int(max(-32000, min(32000, round(d if inside else -d))))
            if abs(v) < 32000 or abs(sdf[j, i]) < 32000:
                worst = max(worst, abs(v - int(sdf[j, i]))); changed += v != sdf[j, i]; sdf[j, i] = v; lkg[j, i] = polys[k][0]
g['b64'] = base64.b64encode(sdf.astype('<i2').tobytes()).decode(); g['lake'] = base64.b64encode(lkg.tobytes()).decode()
print('grid: %d cells changed, largest change %d m' % (changed, worst))

# ---- venues: launch 180 m or more off the new shore, as near the club as that allows; the way out is the open water
for p in W['ports']:
    hit = [li for li in done if W['lakes'][li]['name'] == p['lake']]
    if not hit: continue
    pg = done[hit[0]]; best = None
    for r in range(0, 3000, 25):
        for q in range(1 if r == 0 else 48):
            a = 2 * math.pi * q / 48; pt = Point(p['x'] + r * math.cos(a), p['z'] + r * math.sin(a))
            if pg.contains(pt) and pg.boundary.distance(pt) >= 180: best = pt; break
        if best: break
    bo, bh = -1, 0
    for hd in range(0, 360, 10):
        s = 0
        for dd in range(100, 2501, 100):
            pt = Point(best.x + dd * math.sin(math.radians(hd)), best.y - dd * math.cos(math.radians(hd)))
            if not pg.contains(pt): break
            s += min(600, pg.boundary.distance(pt))
        if s > bo: bo, bh = s, hd
    old = (p['lx'], p['lz']); p['lx'], p['lz'], p['out'] = int(round(best.x)), int(round(best.y)), round(math.radians(bh if bh <= 180 else bh - 360), 3)
    print('%-18s club %4.0f m from the shore; launch moved %4.0f m, out %d deg' % (p['name'], pg.boundary.distance(Point(p['x'], p['z'])), math.hypot(best.x - old[0], best.y - old[1]), bh))
json.dump(W, open(WP, 'w'), separators=(',', ':'))

# ---- the modelled depths of these lakes (data/depth/model_atlas.png: 10 km tiles of 25 m cells, decimetres, water
# only) were drawn inside the old outlines, and "what the depth data calls water is water": rebuild them in the new ones.
# Depth = max x (distance to shore / greatest distance)^p, p chosen to give the published mean. Oneida's tiles are kept.
DEPTHS = {'Lake George': (58, 21), 'Keuka Lake': (57, 31), 'Canandaigua Lake': (84, 39), 'Skaneateles Lake': (91, 44), 'Owasco Lake': (54, 29)}   # max, mean (m)
DP = os.path.join(DATA, 'depth/depth_index.json'); DI = json.load(open(DP)); M = [q for q in DI['patches'] if q['name'] == 'model'][0]
T, RES, N, COLS = M['T'], M['res'], M['n'], M['cols']
atlas = cv2.imread(os.path.join(DATA, 'depth', os.path.basename(M['file'])), cv2.IMREAD_COLOR)[:, :, ::-1]
keep = {}
for tx, tz, c, r, code in M['tiles']:
    cx, cz = (tx + 0.5) * T, (tz + 0.5) * T
    if not any(pg.buffer(15000).contains(Point(cx, cz)) for pg in done.values()): keep[(tx, tz)] = atlas[r * N:(r + 1) * N, c * N:(c + 1) * N].copy()
print('depth tiles kept:', len(keep))
for li, pg in done.items():
    nm = W['lakes'][li]['name']
    if nm not in DEPTHS: continue
    x0, z0, x1, z1 = pg.bounds; tx0, tz0, tx1, tz1 = int(math.floor(x0 / T)), int(math.floor(z0 / T)), int(math.floor(x1 / T)), int(math.floor(z1 / T))
    Wd, Hd = (tx1 - tx0 + 1) * N, (tz1 - tz0 + 1) * N; mask = np.zeros((Hd, Wd), np.uint8)
    px = lambda r: np.array([[(x - tx0 * T) / RES - 0.5, (z - tz0 * T) / RES - 0.5] for x, z in r]).round().astype(np.int32)
    cv2.fillPoly(mask, [px(pg.exterior.coords)], 1)
    for h in pg.interiors: cv2.fillPoly(mask, [px(h.coords)], 0)
    dist = cv2.distanceTransform(mask, cv2.DIST_L2, 5) * RES; inl = mask > 0; dmax = float(dist.max()); mx, mean = DEPTHS[nm]
    lo_p, hi_p = 0.2, 4.0
    for _ in range(40):
        pw = (lo_p + hi_p) / 2
        if float((mx * (dist[inl] / dmax) ** pw).mean()) > mean: lo_p = pw
        else: hi_p = pw
    dep = np.maximum(mx * (dist / dmax) ** pw, 0.4)
    v = np.where(inl, 32768 - np.round(dep * 10), 0).astype(np.int32)
    img = np.zeros((Hd, Wd, 3), np.uint8); img[..., 0] = v >> 8; img[..., 1] = v & 255; img[..., 2] = np.where(inl, 255, 0)
    for tz in range(tz0, tz1 + 1):
        for tx in range(tx0, tx1 + 1):
            t = img[(tz - tz0) * N:(tz - tz0 + 1) * N, (tx - tx0) * N:(tx - tx0 + 1) * N]
            if t[..., 2].any():
                if (tx, tz) in keep: o = keep[(tx, tz)]; t = np.where(t[..., 2:3] > 0, t, o)   # two lakes in one tile
                keep[(tx, tz)] = t
    print('%-18s depth: exponent %.2f, mean %.1f m, max %.0f m' % (nm, pw, dep[inl].mean(), dep[inl].max()))
keys = sorted(keep); rows = (len(keys) + COLS - 1) // COLS; out = np.zeros((rows * N, COLS * N, 3), np.uint8); tiles = []
for k, (tx, tz) in enumerate(keys):
    c, r = k % COLS, k // COLS; out[r * N:(r + 1) * N, c * N:(c + 1) * N] = keep[(tx, tz)]; tiles.append([tx, tz, c, r, 3])
cv2.imwrite(os.path.join(DATA, 'depth', os.path.basename(M['file'])), out[:, :, ::-1]); M['tiles'] = tiles
json.dump(DI, open(DP, 'w'), separators=(',', ':'))
print('model atlas: %d tiles' % len(tiles))
if PREVIEW:
    for li, pg in done.items():
        x0, z0, x1, z1 = pg.bounds; s = 900.0 / max(x1 - x0, z1 - z0); img = np.full((int((z1 - z0) * s) + 40, int((x1 - x0) * s) + 40, 3), 235, np.uint8)
        P = lambda r: np.array([[(x - x0) * s + 20, (z - z0) * s + 20] for x, z in r], np.int32)
        cv2.fillPoly(img, [P(pg.exterior.coords)], (220, 170, 120))
        for h in pg.interiors: cv2.fillPoly(img, [P(h.coords)], (235, 235, 235))
        for p in W['ports']:
            if p['lake'] == W['lakes'][li]['name']: cv2.circle(img, tuple(P([(p['x'], p['z'])])[0]), 5, (0, 0, 255), -1); cv2.circle(img, tuple(P([(p['lx'], p['lz'])])[0]), 4, (0, 0, 0), -1)
        cv2.imwrite(PREVIEW.replace('.png', '_%d.png' % li), img)
