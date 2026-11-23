# Builds the whole-world geography pack in data/world/ from open data:
#   * GSHHG (Wessel & Smith) shorelines, levels 1-3 and Antarctica, via the basemap-data-hires package
#     ("full" resolution inside detail boxes and around every port, "high" resolution elsewhere)
#   * basemap's GSHHG-derived 1.25 arc-minute land / ocean / lake mask
#   * Natural Earth 1:10m bathymetry bands (0, 200, 1000 ... 10000 m), smoothed into a 4 arc-minute depth grid
#   * Natural Earth 1:10m lake names
# Usage: python3 tools/build_world.py <natural-earth-dir> <out-dir>
import sys, os, json, math, struct, zlib, gzip
import numpy as np
import shapefile
from shapely.geometry import Polygon, Point, box, shape
from shapely.strtree import STRtree
from shapely.ops import unary_union
from scipy import ndimage

NE, OUT = sys.argv[1], sys.argv[2]
os.makedirs(OUT, exist_ok=True)
import mpl_toolkits
BD = [os.path.join(d, 'basemap_data') for d in mpl_toolkits.__path__ if os.path.isdir(os.path.join(d, 'basemap_data'))][0]
CFG = json.load(open(os.path.join(os.path.dirname(__file__), 'world_ports.json')))

def read_gshhs(res):
    meta = [l.split() for l in open(os.path.join(BD, 'gshhsmeta_%s.dat' % res))]
    f = open(os.path.join(BD, 'gshhs_%s.dat' % res), 'rb')
    rings = []
    for m in meta:
        lev, area, n, off, nb, rid = int(m[0]), float(m[1]), int(m[2]), int(m[5]), int(m[6]), m[7]
        f.seek(off); p = np.frombuffer(f.read(nb), dtype='<f4').astype('f8').reshape(n, 2)
        rings.append({'lev': lev, 'area': area, 'pts': p, 'id': rid})
    return rings

# ---------------- detail tiles (full resolution) ----------------
detail = set()
for la0, la1, lo0, lo1 in CFG['detail']:
    for la in range(la0, la1):
        for lo in range(lo0, lo1): detail.add((la, lo))
for p in CFG['ports']:
    for d in (p['lat'], p['llat']):
        pass
    la, lo = int(math.floor(p['lat'])), int(math.floor(p['lon']))
    for a in (-1, 0, 1):
        for b in (-1, 0, 1): detail.add((la + a, lo + b))
print('detail tiles', len(detail))

def signed_area(p):
    x, y = p[:, 0], p[:, 1]
    return 0.5 * np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y)

# ---------------- lakes (GSHHG level 2) and their names ----------------
print('reading GSHHG f'); RF = read_gshhs('f')
print('reading GSHHG h'); RH = read_gshhs('h')
lakes_f = [r for r in RF if r['lev'] == 2 and len(r['pts']) >= 4]
lpolys = []
for r in lakes_f:
    pg = Polygon(r['pts']).buffer(0); r['poly'] = pg; lpolys.append(pg)
tree = STRtree(lpolys)
# Natural Earth lake names
named = []
for fn in ('ne_10m_lakes', 'ne_10m_lakes_north_america', 'ne_10m_lakes_europe'):
    sf = shapefile.Reader(os.path.join(NE, fn))
    flds = [f[0] for f in sf.fields[1:]]
    for sr in sf.iterShapeRecords():
        rec = dict(zip(flds, sr.record)); nm = rec.get('name') or rec.get('NAME')
        if not nm: continue
        try: g = shape(sr.shape.__geo_interface__).buffer(0)
        except Exception: continue
        if g.is_empty: continue
        named.append((nm, g))
print('NE named lakes', len(named))
LAKES = [{'name': 'Ocean', 'area': 0}]
ring_lakes = {}  # index in lakes_f -> list of (lake id, NE geometry)
for nm, g in named:
    rp = g.representative_point()
    for k in tree.query(rp):
        if lpolys[k].contains(rp):
            lst = ring_lakes.setdefault(int(k), [])
            if any(LAKES[i]['name'] == nm for i, _ in lst): break
            LAKES.append({'name': nm, 'area': round(g.area * 111 * 111 * math.cos(math.radians(rp.y)), 1)})
            lst.append((len(LAKES) - 1, g)); break
generic = {}
for k, r in enumerate(lakes_f):
    if k not in ring_lakes:
        LAKES.append({'name': 'Lake', 'area': round(r['area'], 2)}); ring_lakes[k] = [(len(LAKES) - 1, None)]
print('lakes', len(LAKES))
# level-3 islands sit in a lake: find the parent lake ring
def lake_for_point(x, y):
    pt = Point(x, y)
    for k in tree.query(pt):
        if lpolys[k].contains(pt): return int(k)
    return -1
def water_id_for(ring_k, x, y):
    lst = ring_lakes.get(ring_k)
    if not lst: return 0
    if len(lst) == 1: return lst[0][0]
    pt = Point(x, y); best, bd = lst[0][0], 1e9
    for i, g in lst:
        d = g.distance(pt) if g is not None else 1e8
        if d < bd: bd, best = d, i
    return best

# map f-level lake rings to h-level lake rings by containment of a point
def lake_ring_of(pts):
    # pick a vertex; the lake whose polygon boundary is nearest
    x, y = pts[len(pts) // 3]
    pt = Point(x, y); best, bd = -1, 1e9
    for k in tree.query(pt.buffer(0.05)):
        d = lpolys[k].exterior.distance(pt)
        if d < bd: bd, best = d, int(k)
    return best if bd < 0.05 else -1

# ---------------- coastline tiles ----------------
def tkey(la, lo): return (la + 90) * 360 + (lo + 180)
def clip_ring(pts, want_keys):
    """split an oriented ring into polylines per 1-degree tile whose key is in want_keys (numpy array)."""
    out = {}
    if np.allclose(pts[0], pts[-1]): pts = pts[:-1]
    a = pts; b = np.roll(pts, -1, axis=0)
    art = ((np.abs(a[:, 0]) >= 179.9999) & (np.abs(b[:, 0]) >= 179.9999)) | ((a[:, 1] <= -89.99) & (b[:, 1] <= -89.99))
    lo0 = np.floor(np.minimum(a[:, 0], b[:, 0])).astype(np.int64); lo1 = np.floor(np.maximum(a[:, 0], b[:, 0])).astype(np.int64)
    la0 = np.floor(np.minimum(a[:, 1], b[:, 1])).astype(np.int64); la1 = np.floor(np.maximum(a[:, 1], b[:, 1])).astype(np.int64)
    single = (lo0 == lo1) & (la0 == la1)
    key = tkey(la0, lo0)
    ok = single & ~art & np.isin(key, want_keys)
    # runs of consecutive accepted edges in the same tile
    code = np.where(ok, key, -1)
    brk = np.flatnonzero(np.diff(code) != 0) + 1
    starts = np.concatenate(([0], brk)); ends = np.concatenate((brk, [len(code)]))
    for s0, e0 in zip(starts, ends):
        c = code[s0]
        if c < 0: continue
        line = np.vstack((a[s0:e0], b[e0 - 1:e0]))
        out.setdefault((int(c // 360 - 90), int(c % 360 - 180)), []).append(line)
    for i in np.flatnonzero(~single & ~art):
        for la in range(la0[i], la1[i] + 1):
            for lo in range(lo0[i], lo1[i] + 1):
                if np.isin(tkey(la, lo), want_keys): out.setdefault((la, lo), []).append(np.vstack((a[i], b[i])))
    return out

TILES = {}
def add_rings(rings, want_keys, is_f):
    ws = set(int(k) for k in want_keys)
    for idx, r in enumerate(rings):
        lev = r['lev']; p = r['pts']
        if len(p) < 3: continue
        bb = (math.floor(p[:, 1].min()), math.floor(p[:, 1].max()), math.floor(p[:, 0].min()), math.floor(p[:, 0].max()))
        if (bb[1] - bb[0] + 1) * (bb[3] - bb[2] + 1) < 400 and not any(tkey(la, lo) in ws for la in range(bb[0], bb[1] + 1) for lo in range(bb[2], bb[3] + 1)): continue
        sa = signed_area(p)
        land_inside = lev in (1, 3, 5)
        # water on the left of the direction of travel: land rings clockwise, lake rings counter-clockwise
        if (land_inside and sa > 0) or (not land_inside and sa < 0): p = p[::-1]
        if lev in (1, 5): wf = lambda x, y: 0
        elif lev == 2:
            k = lakes_f_index.get(id(r), -1) if is_f else lake_ring_of(p)
            wf = (lambda kk: (lambda x, y: water_id_for(kk, x, y)))(k)
        else:  # island in a lake
            k = lake_for_point(p[0][0], p[0][1])
            wf = (lambda kk: (lambda x, y: water_id_for(kk, x, y)))(k)
        for tk, lines in clip_ring(p, want_keys).items():
            for ln in lines:
                if len(ln) < 2: continue
                m = ln[len(ln) // 2]
                TILES.setdefault(tk, []).append((lev, wf(m[0], m[1]), ln))
lakes_f_index = {id(r): k for k, r in enumerate(lakes_f)}
allk = np.arange(180 * 360)
dk = np.array(sorted(tkey(la, lo) for la, lo in detail))
print('clipping full-resolution rings'); add_rings(RF, dk, True)
print('clipping high-resolution rings'); add_rings(RH, np.setdiff1d(allk, dk), False)
print('tiles', len(TILES))

def pack_tile(lst):
    buf = [struct.pack('<I', len(lst))]
    for lev, wid, ln in lst:
        q = np.round(ln * 1e6).astype(np.int64)
        d = np.diff(q, axis=0, prepend=np.zeros((1, 2), dtype=np.int64))
        buf.append(struct.pack('<BII', lev, wid, len(q)))
        buf.append(d.astype('<i4').tobytes())
    raw = b''.join(buf)
    return raw, zlib.compress(raw, 9)
keys = sorted(TILES.keys())
blobs = []; idx = []; off = 0
for k in keys:
    raw, c = pack_tile(TILES[k]); idx.append((k[0], k[1], off, len(c), len(raw))); blobs.append(c); off += len(c)
with open(os.path.join(OUT, 'coast.bin'), 'wb') as f:
    f.write(b'LFXC'); f.write(struct.pack('<II', 1, len(idx)))
    for la, lo, o, c, r in idx: f.write(struct.pack('<hhIII', la, lo, o, c, r))
    for b_ in blobs: f.write(b_)
print('coast.bin', os.path.getsize(os.path.join(OUT, 'coast.bin')) / 1e6, 'MB')

# ---------------- land / ocean / lake mask ----------------
m = np.frombuffer(gzip.open(os.path.join(BD, 'lsmask_1.25min_f.bin')).read(), dtype=np.uint8).reshape(8640, 17280)  # row 0 = south
T = 480  # 10 degrees at 1.25'
with open(os.path.join(OUT, 'mask.bin'), 'wb') as f:
    f.write(b'LFXM'); f.write(struct.pack('<III', 17280, 8640, T))
    ents = []; data = []; off = 0
    for j in range(8640 // T):
        for i in range(17280 // T):
            t = np.ascontiguousarray(m[j * T:(j + 1) * T, i * T:(i + 1) * T])
            c = zlib.compress(t.tobytes(), 9); ents.append((off, len(c))); data.append(c); off += len(c)
    for o, c in ents: f.write(struct.pack('<II', o, c))
    for d in data: f.write(d)
print('mask.bin', os.path.getsize(os.path.join(OUT, 'mask.bin')) / 1e6, 'MB')

# ---------------- bathymetry from Natural Earth bands ----------------
import rasterio.features as rf
from affine import Affine
RES = 1 / 15.0  # 4 arc-minutes
NX, NY = int(360 / RES), int(180 / RES)
tr = Affine(RES, 0, -180, 0, -RES, 90)  # row 0 = north
levels = [0, 200, 1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000]
letters = 'LKJIHGFEDCBA'
band = np.full((NY, NX), -1, dtype=np.int8)
for k, (L, ch) in enumerate(zip(levels, letters)):
    sf = shapefile.Reader(os.path.join(NE, 'ne_10m_bathymetry_%s_%d' % (ch, L)))
    geoms = [(sr.__geo_interface__, 1) for sr in sf.shapes()]
    r = rf.rasterize(geoms, out_shape=(NY, NX), transform=tr, fill=0, dtype='uint8', all_touched=False)
    band[r == 1] = k
    print('band', L, int((r == 1).sum()))
depth = np.full((NY, NX), 65535, dtype=np.uint16)
lv = np.array(levels + [11000], dtype=np.float64)
dep = np.zeros((NY, NX))
for k in range(len(levels)):
    inb = band == k
    if not inb.any(): continue
    shallower = band < k; deeper = band > k
    d1 = ndimage.distance_transform_edt(~shallower) if shallower.any() else np.full(band.shape, 1e3)
    d2 = ndimage.distance_transform_edt(~deeper) if deeper.any() else np.full(band.shape, 1e3)
    top = lv[k]; bot = lv[k + 1] if k + 1 < len(levels) else lv[k] + 500
    t = d1 / np.maximum(1e-6, d1 + d2)
    dep[inb] = (top + (bot - top) * t)[inb]
water = band >= 0
dep = np.where(water, np.maximum(dep, 2), 0)
depth[water] = np.clip(np.round(dep[water]), 1, 65000).astype(np.uint16)
from PIL import Image
Image.fromarray(depth).save(os.path.join(OUT, 'bathy.png'))
print('bathy.png', os.path.getsize(os.path.join(OUT, 'bathy.png')) / 1e6, 'MB')

# ---------------- ports: launch points in clear water and the heading out ----------------
RFBB = np.array([[r['pts'][:, 0].min(), r['pts'][:, 0].max(), r['pts'][:, 1].min(), r['pts'][:, 1].max()] for r in RF])
def water_geom(lat, lon, R=0.15):
    bx = box(lon - R, lat - R, lon + R, lat + R); land = []; lakes = []
    sel = np.flatnonzero((RFBB[:, 1] >= lon - R) & (RFBB[:, 0] <= lon + R) & (RFBB[:, 3] >= lat - R) & (RFBB[:, 2] <= lat + R))
    for ri in sel:
        r = RF[ri]; p = r['pts']
        g = Polygon(p).buffer(0).intersection(bx)
        if g.is_empty: continue
        (land if r['lev'] in (1, 3, 5) else lakes).append((r['lev'], g))
    # lake rings carve water out of land; islands in lakes add land back
    L1 = unary_union([g for l, g in land if l in (1, 5)]) if land else Polygon()
    L2 = unary_union([g for l, g in lakes]) if lakes else Polygon()
    L3 = unary_union([g for l, g in land if l == 3]) if any(l == 3 for l, _ in land) else Polygon()
    landg = L1.difference(L2).union(L3)
    return bx.difference(landg), landg
ports_out = []
for p in CFG['ports']:
    w, landg = water_geom(p['llat'], p['llon'])
    kx = 111320 * math.cos(math.radians(p['llat'])); ky = 110574
    def clear(x, y): return landg.distance(Point(x, y)) * min(kx, ky) if w.contains(Point(x, y)) else -1
    need = 250 if p['region'] != 'world' else 400
    best = None
    for r in range(0, 4000, 50):
        n = 1 if r == 0 else max(8, r // 40)
        for k in range(n):
            a = 2 * math.pi * k / n; x = p['llon'] + r * math.cos(a) / kx; y = p['llat'] + r * math.sin(a) / ky
            c = clear(x, y)
            if c >= need: best = (x, y); break
        if best: break
    if not best: print('!! no clear water for', p['name']); best = (p['llon'], p['llat'])
    # heading out: toward the most open water within 3 km
    bo, bh = -1, 0
    for k in range(36):
        a = math.radians(k * 10); ok = True; s = 0
        for dd in range(200, 3001, 200):
            x = best[0] + dd * math.sin(a) / kx; y = best[1] + dd * math.cos(a) / ky
            c = clear(x, y)
            if c < 50: ok = False; break
            s += c
        if ok and s > bo: bo, bh = s, k * 10
    q = dict(p); q['llon'], q['llat'] = round(best[0], 5), round(best[1], 5); q['out'] = bh
    ports_out.append(q)
    print('%-40s launch %.4f %.4f out %d' % (p['name'], best[1], best[0], bh))

# lake depth parameters (published depths); everything else is scaled from the lake area
KNOWN = {'Lake Michigan': (180, 18000), 'Lake Huron': (120, 14000), 'Lake Superior': (260, 22000), 'Georgian Bay': (90, 9000)}
for L in LAKES[1:]:
    if L['name'] in KNOWN: L['maxDepth'], L['depthL'] = KNOWN[L['name']]
    else:
        s = math.sqrt(max(0.01, L['area']))
        L['maxDepth'] = round(min(120, max(4, s * 1.2)), 1); L['depthL'] = round(max(300, s * 150))
json.dump({'version': 1, 'ports': ports_out, 'lakes': LAKES,
           'bathy': {'file': 'bathy.png', 'lon0': -180 + RES / 2, 'lat0': 90 - RES / 2, 'dlon': RES, 'dlat': -RES, 'nx': NX, 'ny': NY},
           'sources': {'coast': 'GSHHG 2.3.x shorelines (Wessel & Smith), full/high resolution, via basemap-data-hires',
                       'mask': 'GSHHG land/sea/lake mask, 1.25 arc-minute (basemap-data-hires)',
                       'bathy': 'Natural Earth 1:10m bathymetry bands, interpolated (4 arc-minute)',
                       'lakes': 'Natural Earth 1:10m lakes (names)'}},
          open(os.path.join(OUT, 'index.json'), 'w'), indent=0)
print('done')
