#!/usr/bin/env python3
"""Add a small inland lake that the world pack's GSHHG shoreline does not have (first use: Messalonskee Lake, Maine).
Everything comes from the Copernicus GLO-30 tile that covers it (the same source as data/dem):
  * shoreline and islands: the tile's water-body mask (WBM, 1 arc-second), smoothed and traced; the lake is the
    connected water at its own surface height in the DSM. Neighbouring water bodies are added as plain "Lake".
  * depth grid: there is no open digital survey of the lake bed, so depth is modelled from the distance to the
    shore and scaled to the published maximum and mean depth (Maine IFW lake survey). It is NOT a survey.
  * land cover for the venue's scenery file: woods / open ground from the roughness of the DSM (tree canopy is
    rough at 30 m, fields are smooth), wetland where the ground lies within a metre of the lake level.
Writes into <data>: world/coast.bin (tile patched), world/index.json (lake, port, grid, source name),
world/grids/<slug>.png, scenery/<slug>.z + scenery/index.json. Run tools/build_dem.py <cache> <lat>,<lon> for the wind.
usage: add_lake.py <cache dir with Copernicus_DSM_COG_10_..._DEM.tif and ..._DEM_WBM.tif> <data dir> [preview.png]
Data: Copernicus DEM GLO-30 (c) DLR e.V. 2010-2014 and (c) Airbus Defence and Space GmbH 2014-2018, provided under
COPERNICUS by the European Union and ESA."""
import sys, os, json, math, struct, zlib, re
import numpy as np, tifffile, cv2

LAKE = dict(
    name='Messalonskee Lake', tile=(44, -70), seed=(44.475254, -69.791349),   # seed: a point on the lake (sample station 3)
    box=(44.33, 44.62, -69.98, -69.60),                                       # area whose water bodies are added
    max_depth=34.4, mean_depth=10.0,                                          # 113 ft / 33 ft (Maine IFW; Lakes of Maine)
    rise=30, rise_dist=1200,   # shore profile: the DSM less the tree canopy stands about 5 m above the lake at 150 m, 15 m at 550 m, 25 m at 1 km
    port=dict(name='Messalonskee Lake - Sidney boat launch', place='Sidney, ME', lat=44.4907, lon=-69.7766, region='us_east',
              desc='Messalonskee Lake (Snow Pond), the last and deepest of the Belgrade Lakes in central Maine: nine miles long, '
                   'never much more than a mile wide, wooded shores and a summer southwesterly that follows the lake. '
                   'Launch from the state ramp at Sidney on the east shore.'))
CACHE, DATA = sys.argv[1], sys.argv[2]
PREVIEW = sys.argv[3] if len(sys.argv) > 3 else None
la_t, lo_t = LAKE['tile']
nm = 'Copernicus_DSM_COG_10_%s%02d_00_%s%03d_00_DEM' % ('N' if la_t >= 0 else 'S', abs(la_t), 'E' if lo_t >= 0 else 'W', abs(lo_t))
dem = tifffile.imread(os.path.join(CACHE, nm + '.tif')).astype(np.float32)
wbm = tifffile.imread(os.path.join(CACHE, nm + '_WBM.tif'))
NY, NX = dem.shape; PY, PX = 1.0 / NY, 1.0 / NX            # pixel size in degrees; row 0 is the north edge
la0, la1, lo0, lo1 = LAKE['box']
r0, r1 = int(round((la_t + 1 - la1) / PY)), int(round((la_t + 1 - la0) / PY)); c0, c1 = int(round((lo0 - lo_t) / PX)), int(round((lo1 - lo_t) / PX))
dem = dem[r0:r1, c0:c1]; water = wbm[r0:r1, c0:c1] > 0
latN = la_t + 1 - r0 * PY; lonW = lo_t + c0 * PX
KY = 110574.0; KX = 111320.0 * math.cos(math.radians((la0 + la1) / 2)); MY, MX = PY * KY, PX * KX   # metres per pixel
def rc(lat, lon): return int((latN - lat) / PY), int((lon - lonW) / PX)
sr, sc = rc(*LAKE['seed']); level = float(dem[sr, sc]); assert water[sr, sc], 'seed is not on water'
n, lab = cv2.connectedComponents((water & (np.abs(dem - level) < 0.26)).astype(np.uint8), connectivity=4)
main = lab == lab[sr, sc]
print('lake level %.1f m, %.2f km2 (%.0f acres)' % (level, main.sum() * MX * MY / 1e6, main.sum() * MX * MY / 4046.86))
others = water & ~cv2.dilate(main.astype(np.uint8), np.ones((3, 3), np.uint8)).astype(bool)

UP = 4
def trace(mask, min_hole_m2=600, min_m2=0):
    """smoothed outlines of a mask: [(outer ring, [holes])], rings as closed (lon, lat) arrays"""
    up = cv2.resize(mask.astype(np.float32), None, fx=UP, fy=UP, interpolation=cv2.INTER_CUBIC)
    up = cv2.GaussianBlur(up, (0, 0), 1.3); b = (up > 0.5).astype(np.uint8)
    cs, hier = cv2.findContours(b, cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE)
    def ll(c):
        c = cv2.approxPolyDP(c, 0.6, True).reshape(-1, 2).astype(np.float64)
        if len(c) < 4: return None
        p = np.stack((lonW + (c[:, 0] + 0.5) / UP * PX, latN - (c[:, 1] + 0.5) / UP * PY), axis=1)
        return np.vstack((p, p[:1]))
    def area_m2(p): x, y = p[:, 0] * KX, p[:, 1] * KY; return 0.5 * float(np.sum(x[:-1] * y[1:] - x[1:] * y[:-1]))
    out = []
    if hier is None: return out, b
    for i, c in enumerate(cs):
        if hier[0][i][3] >= 0: continue
        p = ll(c)
        if p is None or abs(area_m2(p)) < min_m2: continue
        if area_m2(p) < 0: p = p[::-1]                       # water on the left: lake rings counter-clockwise
        holes = []; k = hier[0][i][2]
        while k >= 0:
            h = ll(cs[k])
            if h is not None and abs(area_m2(h)) >= min_hole_m2: holes.append(h if area_m2(h) < 0 else h[::-1])   # islands clockwise
            k = hier[0][k][0]
        out.append((p, holes))
    return out, b
main_rings, main_up = trace(main)
main_rings.sort(key=lambda t: -len(t[0])); outer, islands = main_rings[0]
print('shoreline: %d points, %d islands' % (len(outer), len(islands)))
other_rings, _ = trace(others, min_m2=60000)
print('other water bodies:', len(other_rings))

# ---------------- depth grid ----------------
G = 8.0                                                      # metres per cell
gh, gw = int(round(main_up.shape[0] * MY / UP / G)), int(round(main_up.shape[1] * MX / UP / G))
mg = cv2.resize(main_up, (gw, gh), interpolation=cv2.INTER_NEAREST)
dist = cv2.distanceTransform(mg, cv2.DIST_L2, 5) * G
dmax = float(dist.max()); inl = mg > 0
lo_p, hi_p = 0.4, 3.0
for _ in range(40):                                          # exponent that gives the published mean depth
    p = (lo_p + hi_p) / 2; m = float((LAKE['max_depth'] * (dist[inl] / dmax) ** p).mean())
    if m > LAKE['mean_depth']: lo_p = p
    else: hi_p = p
depth = LAKE['max_depth'] * (dist / dmax) ** p
iy, ix = np.unravel_index(np.argmax(dist), dist.shape)
print('depth model: exponent %.2f, mean %.1f m, max %.1f m at %.4f %.4f (%.0f m from shore)' % (p, depth[inl].mean(), depth.max(), latN - (iy + 0.5) * G / KY, lonW + (ix + 0.5) * G / KX, dmax))
ys, xs = np.nonzero(inl); y0, y1, x0, x1 = max(0, ys.min() - 8), min(gh, ys.max() + 9), max(0, xs.min() - 8), min(gw, xs.max() + 9)
near = cv2.dilate(mg, np.ones((7, 7), np.uint8)) > 0         # a shallow fringe so the traced shoreline never falls off the grid
dg = np.where(inl, np.maximum(depth, 0.4), np.where(near, 0.4, -1))[y0:y1, x0:x1]
png = np.where(dg >= 0, np.clip(np.round(dg * 10) + 1, 1, 65535), 0).astype(np.uint16)
slug = re.sub(r'[^a-z0-9]+', '_', LAKE['name'].lower()).strip('_')
os.makedirs(os.path.join(DATA, 'world/grids'), exist_ok=True)
cv2.imwrite(os.path.join(DATA, 'world/grids/%s.png' % slug), png)
grid = dict(file='grids/%s.png' % slug, kind='depth', src=12, res=G, lat1=latN - y0 * G / KY, lon0=lonW + x0 * G / KX, dlat=-G / KY, dlon=G / KX, nx=int(png.shape[1]), ny=int(png.shape[0]), centre=True)

# ---------------- launch point and the way out ----------------
P = LAKE['port']; pr, pc = (latN - P['lat']) * KY / G, (P['lon'] - lonW) * KX / G
yy, xx = np.mgrid[0:gh, 0:gw]; d2 = (yy - pr) ** 2 + (xx - pc) ** 2
ok = dist >= 250; assert ok.any()
k = np.argmin(np.where(ok, d2, 1e18)); ly, lx = divmod(int(k), gw)
best, out_h = -1, 0
for hd in range(0, 360, 10):
    s = 0
    for dd in range(100, 2001, 100):
        y, x = int(ly - dd * math.cos(math.radians(hd)) / G), int(lx + dd * math.sin(math.radians(hd)) / G)
        if y < 0 or x < 0 or y >= gh or x >= gw or dist[y, x] < 40: break
        s += dist[y, x]
    if s > best: best, out_h = s, hd
port = dict(name=P['name'], lake=LAKE['name'], place=P['place'], lat=P['lat'], lon=P['lon'], llat=round(latN - (ly + 0.5) * G / KY, 5), llon=round(lonW + (lx + 0.5) * G / KX, 5), region=P['region'], desc=P['desc'], out=out_h)
print('launch %.5f %.5f (%.0f m from the ramp), out %d' % (port['llat'], port['llon'], math.sqrt(d2[ly, lx]) * G, out_h))

# ---------------- land cover from the DSM ----------------
hp = dem - cv2.blur(dem, (3, 3))
rough = np.sqrt(cv2.blur(hp * hp, (7, 7)))                   # small-scale relief: tree canopy is rough at 30 m, fields are smooth
openl = (rough < 0.90) & ~water
openl = cv2.morphologyEx(openl.astype(np.uint8), cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
openl = cv2.morphologyEx(openl, cv2.MORPH_CLOSE, np.ones((3, 3), np.uint8)).astype(bool) & ~water
nearlake = cv2.dilate(main.astype(np.uint8), cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (25, 25))) > 0
wet = (dem < level + 1.0) & ~water & nearlake & openl
wet = cv2.morphologyEx(wet.astype(np.uint8), cv2.MORPH_OPEN, np.ones((3, 3), np.uint8)).astype(bool)
forest = ~openl & ~water
ys, xs = np.nonzero(main); cy, cx = (ys.min() + ys.max()) / 2, (xs.min() + xs.max()) / 2
clat, clon = latN - (cy + 0.5) * PY, lonW + (cx + 0.5) * PX
HALF = 8200.0
kxs = 111320.0 * math.cos(math.radians(clat))
def polys(mask, cls, min_m2, tol):
    """outlines of a mask as land-use polygons (metres east/north of the centre); holes come back as woods"""
    cs, hier = cv2.findContours(mask.astype(np.uint8), cv2.RETR_CCOMP, cv2.CHAIN_APPROX_NONE); out = []
    if hier is None: return out
    for i, c in enumerate(cs):
        hole = hier[0][i][3] >= 0
        a = cv2.contourArea(c) * MX * MY
        if a < min_m2: continue
        c = cv2.approxPolyDP(c, tol, True).reshape(-1, 2).astype(np.float64)
        if len(c) < 4: continue
        e = (lonW + (c[:, 0] + 0.5) * PX - clon) * kxs; nn = (latN - (c[:, 1] + 0.5) * PY - clat) * KY
        if np.all(np.abs(e) > HALF) or np.all(np.abs(nn) > HALF): continue
        k = 1 if hole else (cls if cls != 7 or a >= 30000 else 2)    # small clearings: grass with a few trees
        out.append((a, [k] + [int(round(v)) for q in zip(e, nn) for v in q]))
    return out
B = HALF + 400
lu = [(1e12, [1, -B, -B, B, -B, B, B, -B, B])] + polys(openl & ~wet, 7, 5000, 0.8) + polys(wet, 6, 3000, 0.8)   # woods everywhere, then what is open
frac = forest.sum() / float((~water).sum())
print('land cover: %.0f%% woods, %d polygons' % (frac * 100, len(lu)))
scen = dict(lat=clat, lon=clon, half=HALF, b=[], B=[], r=[], names=[], l=[q for a, q in sorted(lu, key=lambda t: -t[0])])
pslug = re.sub(r'[^a-z0-9]+', '_', P['name'].lower()).strip('_')[:40]
os.makedirs(os.path.join(DATA, 'scenery'), exist_ok=True)
open(os.path.join(DATA, 'scenery', pslug + '.z'), 'wb').write(zlib.compress(json.dumps(scen, separators=(',', ':')).encode(), 9))
SI = json.load(open(os.path.join(DATA, 'scenery/index.json')))
SI['venues'] = [v for v in SI['venues'] if v['name'] != P['name']] + [{'name': P['name'], 'file': pslug + '.z', 'buildings': 0, 'roads': 0}]
if 'Copernicus' not in SI['note']: SI['note'] += '; ' + P['name'] + ': land cover derived from Copernicus DEM GLO-30 (tools/add_lake.py)'
json.dump(SI, open(os.path.join(DATA, 'scenery/index.json'), 'w'), indent=0)

# ---------------- world pack: index and shoreline tile ----------------
IP = os.path.join(DATA, 'world/index.json'); I = json.load(open(IP))
def lake_id(name, tag, **kw):
    for i, L in enumerate(I['lakes']):
        if L.get('added') == tag: L.update(kw); return i
    I['lakes'].append(dict(name=name, added=tag, **kw)); return len(I['lakes']) - 1
wid = lake_id(LAKE['name'], slug, area=round(main.sum() * MX * MY / 1e6, 1), maxDepth=LAKE['max_depth'], depthL=400, rise=LAKE['rise'], riseDist=LAKE['rise_dist'])
wid2 = lake_id('Lake', slug + '_near', area=4.0, maxDepth=12, depthL=300)
I['ports'] = [q for q in I['ports'] if q['name'] != port['name']] + [port]
I['grids'] = [grid] + [g for g in I.get('grids', []) if g['file'] != grid['file']]
I.setdefault('srcNames', {})['12'] = 'Shoreline: Copernicus GLO-30 water mask; depths modelled to the published maximum and mean (not a survey)'
I.setdefault('lakeSurface', {})[LAKE['name']] = round(level, 1)
json.dump(I, open(IP, 'w'), indent=0)

CP = os.path.join(DATA, 'world/coast.bin'); b = open(CP, 'rb').read(); assert b[:4] == b'LFXC'
ver, nt = struct.unpack_from('<II', b, 4); o = 12; idx = []
for _ in range(nt): idx.append(struct.unpack_from('<hhIII', b, o)); o += 16
tiles = {(la, lo): (b[o + off:o + off + cl], rl) for la, lo, off, cl, rl in idx}
lines = []
if LAKE['tile'] in tiles:
    raw = zlib.decompress(tiles[LAKE['tile']][0]); cnt, = struct.unpack_from('<I', raw, 0); q = 4
    for _ in range(cnt):
        lev, w, m = struct.unpack_from('<BII', raw, q); q += 9
        pts = np.cumsum(np.frombuffer(raw, dtype='<i4', count=m * 2, offset=q).reshape(m, 2).astype(np.int64), axis=0) * 1e-6; q += m * 8
        if w not in (wid, wid2): lines.append((lev, w, pts))
kept = len(lines)
lines.append((2, wid, outer)); lines += [(3, wid, h) for h in islands]
for ring, holes in other_rings: lines.append((2, wid2, ring)); lines += [(3, wid2, h) for h in holes]
buf = [struct.pack('<I', len(lines))]
for lev, w, ln in lines:
    qq = np.round(np.asarray(ln) * 1e6).astype(np.int64); d = np.diff(qq, axis=0, prepend=np.zeros((1, 2), dtype=np.int64))
    buf.append(struct.pack('<BII', lev, w, len(qq))); buf.append(d.astype('<i4').tobytes())
raw = b''.join(buf); tiles[LAKE['tile']] = (zlib.compress(raw, 9), len(raw))
keys = sorted(tiles); off = 0
with open(CP, 'wb') as f:
    f.write(b'LFXC'); f.write(struct.pack('<II', ver, len(keys)))
    for k in keys: f.write(struct.pack('<hhIII', k[0], k[1], off, len(tiles[k][0]), tiles[k][1])); off += len(tiles[k][0])
    for k in keys: f.write(tiles[k][0])
print('coast tile %s: %d lines kept, %d added; lake ids %d, %d' % (LAKE['tile'], kept, len(lines) - kept, wid, wid2))

if PREVIEW:
    S = 3; img = np.zeros((dem.shape[0] * S, dem.shape[1] * S, 3), np.uint8); img[:] = (190, 215, 200)
    big = lambda m: cv2.resize(m.astype(np.uint8), None, fx=S, fy=S, interpolation=cv2.INTER_NEAREST) > 0
    img[big(forest)] = (70, 120, 60); img[big(wet)] = (150, 170, 120); img[big(water)] = (200, 160, 110)
    def px(p): return np.stack(((p[:, 0] - lonW) / PX * S, (latN - p[:, 1]) / PY * S), axis=1).astype(np.int32)
    cv2.polylines(img, [px(outer)], True, (0, 0, 255), 1, cv2.LINE_AA)
    for h in islands: cv2.polylines(img, [px(h)], True, (0, 200, 255), 1, cv2.LINE_AA)
    for ring, holes in other_rings: cv2.polylines(img, [px(ring)], True, (255, 0, 0), 1, cv2.LINE_AA)
    for la, lo, col in ((P['lat'], P['lon'], (0, 0, 0)), (port['llat'], port['llon'], (255, 255, 255))): cv2.circle(img, (int((lo - lonW) / PX * S), int((latN - la) / PY * S)), 5, col, -1)
    cv2.imwrite(PREVIEW, img)
