#!/usr/bin/env python3
"""Add a small inland lake that the world pack's GSHHG shoreline does not have (first use: Messalonskee Lake, Maine).
Everything comes from the Copernicus GLO-30 tile that covers it (the same source as data/dem):
  * shoreline and islands: the tile's water-body mask (WBM, 1 arc-second), smoothed and traced; the lake is the
    connected water at its own surface height in the DSM. Neighbouring water bodies are added as plain "Lake".
  * depth grid: from the soundings listed with the lake (read off the Maine IFW lake survey map), interpolated; a lake
    without soundings gets a depth modelled from the distance to shore and scaled to its published maximum and mean.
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
    # Soundings in feet read from the Maine IFW lake survey map (surveyed 1940, resurveyed 1963, revised 1989), placed by fitting the
    # map's outline to the shoreline: good to about 150 m along the lake, better across it. The 6 ft one is the map's "submerged
    # island", which gives no depth: an assumed shoal.
    soundings=[(44.46614, -69.81299, 10), (44.46500, -69.81000, 32), (44.46444, -69.80779, 32), (44.46362, -69.80464, 31), (44.46263, -69.80272, 31),
               (44.46178, -69.80020, 32), (44.46104, -69.79790, 31), (44.46017, -69.79590, 25), (44.46094, -69.82032, 10), (44.46018, -69.81870, 15),
               (44.45936, -69.81658, 15), (44.45850, -69.81424, 18), (44.45763, -69.81243, 20), (44.45666, -69.81007, 22), (44.45563, -69.80799, 23),
               (44.45472, -69.80603, 23), (44.45361, -69.80347, 23), (44.45268, -69.80179, 23), (44.45165, -69.79904, 22), (44.45066, -69.81608, 10),
               (44.44974, -69.81331, 10), (44.44809, -69.80921, 10), (44.44695, -69.80648, 12), (44.44486, -69.80244, 14), (44.44481, -69.80235, 12),
               (44.44514, -69.81439, 5), (44.44412, -69.81222, 6), (44.44281, -69.80974, 10), (44.44261, -69.80800, 6), (44.47384, -69.80678, 20),
               (44.47287, -69.80515, 22), (44.47203, -69.80350, 31), (44.47154, -69.80174, 41), (44.47084, -69.79945, 40), (44.47004, -69.79775, 43),
               (44.46913, -69.79591, 38), (44.46848, -69.79377, 32), (44.46762, -69.79174, 31), (44.46708, -69.79036, 31), (44.46639, -69.78828, 28),
               (44.47949, -69.80039, 10), (44.47817, -69.79779, 30), (44.47739, -69.79536, 31), (44.47621, -69.79269, 44), (44.47458, -69.78714, 33),
               (44.47304, -69.78357, 50), (44.47164, -69.78048, 15), (44.48608, -69.79572, 17), (44.48512, -69.79341, 60), (44.48353, -69.79094, 50),
               (44.48279, -69.78856, 35), (44.48184, -69.78564, 44), (44.48086, -69.78296, 51), (44.48034, -69.78090, 36), (44.48957, -69.78711, 6),
               (44.49326, -69.78927, 27), (44.49221, -69.78682, 52), (44.49156, -69.78517, 60), (44.49086, -69.78384, 61), (44.49002, -69.78186, 84),
               (44.48924, -69.78006, 96), (44.48860, -69.77889, 58), (44.49775, -69.78525, 12), (44.49663, -69.78326, 45), (44.49561, -69.78160, 60),
               (44.49469, -69.77967, 77), (44.49352, -69.77794, 113), (44.49231, -69.77603, 33), (44.50374, -69.77947, 14), (44.50290, -69.77815, 34),
               (44.50204, -69.77685, 42), (44.50121, -69.77530, 60), (44.50026, -69.77376, 73), (44.49960, -69.77231, 88), (44.49879, -69.77108, 14),
               (44.50632, -69.77204, 10), (44.50565, -69.77111, 56), (44.50490, -69.76950, 77), (44.50401, -69.76773, 70), (44.50320, -69.76681, 12),
               (44.51239, -69.76384, 32), (44.51155, -69.76259, 69), (44.51074, -69.76108, 68), (44.50969, -69.76071, 22), (44.51786, -69.75972, 10),
               (44.51709, -69.75944, 31), (44.51508, -69.75458, 40), (44.51467, -69.75453, 18), (44.52089, -69.75139, 10), (44.52059, -69.74951, 30),
               (44.51983, -69.74832, 22), (44.52339, -69.74642, 30), (44.52705, -69.74608, 25), (44.52559, -69.74476, 30), (44.52479, -69.74398, 15),
               (44.53039, -69.74109, 8), (44.52925, -69.73964, 34), (44.52853, -69.74009, 32), (44.53996, -69.72317, 23), (44.54004, -69.72511, 22),
               (44.54022, -69.72467, 39), (44.53988, -69.72507, 20), (44.53694, -69.72978, 29), (44.53250, -69.73536, 15), (44.53299, -69.73562, 17),
               (44.53213, -69.73250, 33)],
    # Islets too small for the 30 m water mask, from the survey map (positions good to about 150 m, sizes assumed):
    # Greeley's Island off the west shore south of mid-lake. (The unnamed one south-west of Crowell Island is left out:
    # where the map puts it is shore on the real outline.)
    islets=[(44.4700, -69.8020, 22, "Greeley Island")],
    more_ports=[dict(name='Messalonskee Lake - Oakland boat launch', place='Oakland, ME', lat=44.5405, lon=-69.7264, region='us_east', clear=110,
                     desc='The north end of Messalonskee Lake (Snow Pond) at Oakland, by the dam: a narrow arm between wooded shores that opens southward past Crowell and Blake Islands into the main lake.')],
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
for la, lo, rad, nm_ in LAKE.get('islets', []):
    cx, cy = (lo - lonW) / PX * UP - 0.5, (latN - la) / PY * UP - 0.5; rx, ry = rad / (MX / UP), rad / (MY / UP)
    assert main_up[int(cy), int(cx)] == 1, 'islet %s is not on the water' % nm_
    cv2.ellipse(main_up, (int(round(cx)), int(round(cy))), (max(1, int(round(rx))), max(1, int(round(ry)))), 0, 0, 360, 0, -1)
    islands.append(np.array([[lo + rad * math.cos(-a_) / KX, la + rad * math.sin(-a_) / KY] for a_ in np.linspace(0, 2 * math.pi, 17)]))   # clockwise, closed
print('shoreline: %d points, %d islands' % (len(outer), len(islands)))
other_rings, _ = trace(others, min_m2=60000)
print('other water bodies:', len(other_rings))

# ---------------- depth grid ----------------
G = 8.0                                                      # metres per cell
gh, gw = int(round(main_up.shape[0] * MY / UP / G)), int(round(main_up.shape[1] * MX / UP / G))
mg = cv2.resize(main_up, (gw, gh), interpolation=cv2.INTER_NEAREST)
dist = cv2.distanceTransform(mg, cv2.DIST_L2, 5) * G
dmax = float(dist.max()); inl = mg > 0
if LAKE.get('soundings'):
    # each sounding says how much deeper or shallower the bed is there than a plain shelving shore would make it;
    # that ratio is spread between the soundings (inverse distance cubed) and applied to the shelf everywhere
    shelf = lambda d: 1 - np.exp(-np.maximum(d, 0) / 120.0)
    sp = np.array([((lo - lonW) * KX / G, (latN - la) * KY / G, ft * 0.3048) for la, lo, ft in LAKE['soundings']])
    ds = np.array([dist[min(gh - 1, max(0, int(y))), min(gw - 1, max(0, int(x)))] for x, y, z in sp])
    ratio = sp[:, 2] / shelf(np.maximum(ds, 40.0))
    depth = np.zeros_like(dist); yy, xx = np.nonzero(inl)
    for a in range(0, len(yy), 20000):
        y_, x_ = yy[a:a + 20000], xx[a:a + 20000]
        d2 = ((x_[:, None] + 0.5 - sp[None, :, 0]) ** 2 + (y_[:, None] + 0.5 - sp[None, :, 1]) ** 2) * G * G + 30.0 ** 2
        wgt = d2 ** -1.5; depth[y_, x_] = (wgt * ratio[None, :]).sum(axis=1) / wgt.sum(axis=1)
    depth = np.minimum(depth * shelf(dist), LAKE['max_depth'])
    how = '%d soundings' % len(sp)
else:
    lo_p, hi_p = 0.4, 3.0
    for _ in range(40):                                      # no soundings: the exponent that gives the published mean depth
        p = (lo_p + hi_p) / 2; m = float((LAKE['max_depth'] * (dist[inl] / dmax) ** p).mean())
        if m > LAKE['mean_depth']: lo_p = p
        else: hi_p = p
    depth = LAKE['max_depth'] * (dist / dmax) ** p; how = 'shore-distance model, exponent %.2f' % p
iy, ix = np.unravel_index(np.argmax(depth), depth.shape)
print('depth: %s; mean %.1f m (published %.1f), max %.1f m at %.4f %.4f' % (how, depth[inl].mean(), LAKE['mean_depth'], depth.max(), latN - (iy + 0.5) * G / KY, lonW + (ix + 0.5) * G / KX))
ys, xs = np.nonzero(inl); y0, y1, x0, x1 = max(0, ys.min() - 8), min(gh, ys.max() + 9), max(0, xs.min() - 8), min(gw, xs.max() + 9)
near = cv2.dilate(mg, np.ones((7, 7), np.uint8)) > 0         # a shallow fringe so the traced shoreline never falls off the grid
dg = np.where(inl, np.maximum(depth, 0.4), np.where(near, 0.4, -1))[y0:y1, x0:x1]
png = np.where(dg >= 0, np.clip(np.round(dg * 10) + 1, 1, 65535), 0).astype(np.uint16)
slug = re.sub(r'[^a-z0-9]+', '_', LAKE['name'].lower()).strip('_')
os.makedirs(os.path.join(DATA, 'world/grids'), exist_ok=True)
cv2.imwrite(os.path.join(DATA, 'world/grids/%s.png' % slug), png)
grid = dict(file='grids/%s.png' % slug, kind='depth', src=12, res=G, lat1=latN - y0 * G / KY, lon0=lonW + x0 * G / KX, dlat=-G / KY, dlon=G / KX, nx=int(png.shape[1]), ny=int(png.shape[0]), centre=True)

# ---------------- launch points and the way out ----------------
yy, xx = np.mgrid[0:gh, 0:gw]; ports = []
for P in [LAKE['port']] + LAKE.get('more_ports', []):
    pr, pc = (latN - P['lat']) * KY / G, (P['lon'] - lonW) * KX / G; d2 = (yy - pr) ** 2 + (xx - pc) ** 2
    ok = dist >= P.get('clear', 250); assert ok.any()
    k = np.argmin(np.where(ok, d2, 1e18)); ly, lx = divmod(int(k), gw)
    best, out_h = -1, 0
    for hd in range(0, 360, 10):
        sc_ = 0
        for dd in range(100, 2001, 100):
            y, x = int(ly - dd * math.cos(math.radians(hd)) / G), int(lx + dd * math.sin(math.radians(hd)) / G)
            if y < 0 or x < 0 or y >= gh or x >= gw or dist[y, x] < 40: break
            sc_ += dist[y, x]
        if sc_ > best: best, out_h = sc_, hd
    ports.append(dict(name=P['name'], lake=LAKE['name'], place=P['place'], lat=P['lat'], lon=P['lon'], llat=round(latN - (ly + 0.5) * G / KY, 5), llon=round(lonW + (lx + 0.5) * G / KX, 5), region=P['region'], desc=P['desc'], out=out_h))
    print('%s: launch %.5f %.5f (%.0f m from the ramp), out %d' % (P['name'], ports[-1]['llat'], ports[-1]['llon'], math.sqrt(d2[ly, lx]) * G, out_h))
P = LAKE['port']; port = ports[0]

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
SI['venues'] = [v for v in SI['venues'] if v['name'] not in [q['name'] for q in ports]] + [{'name': q['name'], 'file': pslug + '.z', 'buildings': 0, 'roads': 0} for q in ports]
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
I['ports'] = [q for q in I['ports'] if q['name'] not in [r['name'] for r in ports]] + ports
I['grids'] = [grid] + [g for g in I.get('grids', []) if g['file'] != grid['file']]
I.setdefault('srcNames', {})['12'] = ('Maine IFW lake survey soundings, interpolated; shoreline from Copernicus GLO-30' if LAKE.get('soundings') else 'Shoreline: Copernicus GLO-30 water mask; depths modelled to the published maximum and mean (not a survey)')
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
