# Builds the measured-depth layers of the whole-world pack (data/world/):
#   * bathy.png  - global 4 arc-minute ocean depth from SRTM30_PLUS (block mean of the 30" sea cells)
#   * grids/*.png - finer regional grids, used in place of the 4' grid where they exist:
#       - SRTM30_PLUS 30 arc-second topography/bathymetry (elevation; Great Lakes bottoms included)
#         for the US East Coast + Bermuda, the upper Great Lakes and a box around every world harbour
#       - NOAA NOS estuarine bathymetric DEM, Chesapeake Bay (M130), 3 arc-second, MLLW soundings 1859-1993
#       - Narragansett Bay / Rhode Island Sound / Block Island Sound depth zones from NOAA charts
#         (RIGIS, 20 ft intervals), turned into a 1.5 arc-second depth surface
# Sources (all fetched from GitHub mirrors; NOAA/NCEI/GEBCO servers are not reachable from the build machines):
#   SRTM30_PLUS (Becker, Sandwell et al. 2009, Scripps/UCSD) as 10x10 degree PNG tiles (the 0-10 S band is missing there):
#     https://github.com/jaanga/terrain-srtm30-plus-data-10degree  (R + 256 G, B=255 for negative; metres)
#   NOAA NOS estuarine bathymetry, Chesapeake Bay M130 3 arc-second DEM:
#     https://github.com/ChesapeakeCommons/Bay-Bathymetry (ChesapeakeBayBathy/3ArcSecond/M130_B90.zip)
#   RIGIS bathymetric depth zones (NOAA chart contours, 20 ft), Narragansett Bay and Block Island Sound:
#     https://github.com/NewportDataPortal/RIGIS-bathymetry
# Usage: python3 tools/build_depth_grids.py <cache-dir> <data/world>
import sys, os, json, math, zipfile, io, subprocess, urllib.request
import numpy as np
from PIL import Image
from scipy import ndimage

CACHE, OUT = sys.argv[1], sys.argv[2]
os.makedirs(CACHE, exist_ok=True); os.makedirs(os.path.join(OUT, 'grids'), exist_ok=True)
RAW = 'https://raw.githubusercontent.com/'

def fetch(url, path):
    if os.path.exists(path) and os.path.getsize(path) > 2000: return path
    os.makedirs(os.path.dirname(path), exist_ok=True)
    subprocess.run(['curl', '-s', '-m', '300', '-o', path, url], check=False)
    return path

# ---------------- SRTM30_PLUS tiles ----------------
def tile_name(la, lo):  # la, lo: the tile's south-west corner; south tiles are named by their northern edge
    ln = 'n%02d' % la if la >= 0 else 's%02d' % (-(la + 10))
    return ln + ('e%03d' % lo if lo >= 0 else 'w%03d' % (-lo))
_tc = {}
def tile(la, lo):
    k = (la, lo)
    if k in _tc: return _tc[k]
    if len(_tc) > 40: _tc.clear()
    n = tile_name(la, lo); p = fetch(RAW + 'jaanga/terrain-srtm30-plus-data-10degree/gh-pages/images/%s.png' % n, os.path.join(CACHE, 'srtm', n + '.png'))
    try:
        a = np.array(Image.open(p)).astype(np.int32)
        v = a[..., 0] + 256 * a[..., 1] - 65536 * (a[..., 2] > 127)
    except Exception:
        v = None   # the mirror has no tiles for 0-10 S
    if v is not None and v.shape != (1200, 1200): v = None
    _tc[k] = v
    return v
def srtm_box(lat0, lat1, lon0, lon1):
    """30" elevations for [lat0,lat1]x[lon0,lon1] (degrees, multiples of 1/120), row 0 = north."""
    ny, nx = int(round((lat1 - lat0) * 120)), int(round((lon1 - lon0) * 120))
    out = np.full((ny, nx), -32768, dtype=np.int32)   # stored as 0 = no data
    for la in range(int(math.floor(lat0 / 10)) * 10, int(math.ceil(lat1 / 10)) * 10, 10):
        for lo in range(int(math.floor(lon0 / 10)) * 10, int(math.ceil(lon1 / 10)) * 10, 10):
            t = tile(la, ((lo + 180) % 360) - 180)
            if t is None: continue
            # overlap in tile pixel space (tile row 0 = la+10)
            a0, a1 = max(lat0, la), min(lat1, la + 10); b0, b1 = max(lon0, lo), min(lon1, lo + 10)
            if a0 >= a1 or b0 >= b1: continue
            tr0, tr1 = int(round((la + 10 - a1) * 120)), int(round((la + 10 - a0) * 120))
            tc0, tc1 = int(round((b0 - lo) * 120)), int(round((b1 - lo) * 120))
            orr, oc = int(round((lat1 - a1) * 120)), int(round((b0 - lon0) * 120))
            out[orr:orr + tr1 - tr0, oc:oc + tc1 - tc0] = t[tr0:tr1, tc0:tc1]
    return out

def save16(arr, name):
    p = os.path.join(OUT, 'grids', name); Image.fromarray(arr.astype(np.uint16)).save(p, optimize=True)
    return os.path.getsize(p)

grids = []
SRC_SRTM, SRC_CHES, SRC_RIGIS = 9, 10, 11

# ---------------- global 4' ocean grid ----------------
if '--skip-global' not in sys.argv:
    RES = 1 / 15.0; NX, NY = 5400, 2700
    depth = np.full((NY, NX), 65535, dtype=np.uint16)
    old = np.array(Image.open(os.path.join(OUT, 'bathy.png')))   # Natural Earth band grid, kept where SRTM30_PLUS tiles are missing (0-10 S)
    for la in range(-90, 90, 10):
        for lo in range(-180, 180, 10):
            t = tile(la, lo)
            r0, c0 = int((90 - (la + 10)) * 15), int((lo + 180) * 15)
            if t is None: depth[r0:r0 + 150, c0:c0 + 150] = old[r0:r0 + 150, c0:c0 + 150]; continue
            b = t.reshape(150, 8, 150, 8).transpose(0, 2, 1, 3).reshape(150, 150, 64)
            sea = b < 0; n = sea.sum(axis=2)
            mean = np.where(n > 0, -(np.where(sea, b, 0).sum(axis=2)) / np.maximum(n, 1), 0)
            blk = np.where(n > 0, np.clip(np.round(mean), 1, 65000), 65535).astype(np.uint16)
            depth[r0:r0 + 150, c0:c0 + 150] = blk
    Image.fromarray(depth).save(os.path.join(OUT, 'bathy.png'), optimize=True)
    print('bathy.png', os.path.getsize(os.path.join(OUT, 'bathy.png')) / 1e6, 'MB')

# ---------------- regional 30" elevation grids ----------------
def add_srtm(name, lat0, lat1, lon0, lon1):
    e = srtm_box(lat0, lat1, lon0, lon1)
    sz = save16(np.clip(e + 32768, 0, 65535), name + '.png')
    grids.append({'file': 'grids/%s.png' % name, 'kind': 'elev', 'src': SRC_SRTM, 'res': 925.0,
                  'lat1': lat1, 'lon0': lon0, 'dlat': -1 / 120, 'dlon': 1 / 120, 'nx': e.shape[1], 'ny': e.shape[0], 'centre': True})
    print(name, e.shape, sz / 1e6, 'MB')
    return (lat0, lat1, lon0, lon1)

boxes = [add_srtm('srtm30_us_east', 30, 47, -82, -59), add_srtm('srtm30_upper_lakes', 41, 49.5, -92.5, -79)]
idx = json.load(open(os.path.join(OUT, 'index.json')))
for p in idx['ports']:
    la, lo = p['lat'], p['lon']
    if any(b[0] + 1 <= la <= b[1] - 1 and b[2] + 1 <= lo <= b[3] - 1 for b in boxes): continue
    lat0 = math.floor((la - 2) * 4) / 4; lon0 = math.floor((lo - 2) * 4) / 4
    slug = ''.join(c if c.isalnum() else '_' for c in p['name'].lower())[:24].strip('_')
    boxes.append(add_srtm('srtm30_' + slug, lat0, lat0 + 4, lon0, lon0 + 4))

# ---------------- Chesapeake Bay: NOS estuarine bathymetric DEM (3") ----------------
def read_usgs_dem(buf):
    A = buf[:1024].decode('latin1'); pos = 1024; profs = []
    while pos + 144 <= len(buf):
        blk = buf[pos:pos + 1024].decode('latin1')
        if not blk.strip(): pos += 1024; continue
        h = blk[:144]
        try:
            m = int(h[12:18]); x = float(h[24:48].replace('D', 'E')); y = float(h[48:72].replace('D', 'E')); zd = float(h[72:96].replace('D', 'E'))
        except ValueError: break
        vals = []
        def take(s, k): return [int(s[i * 6:i * 6 + 6]) for i in range(k) if s[i * 6:i * 6 + 6].strip()]
        vals += take(blk[144:], min(146, m)); pos += 1024
        while len(vals) < m:
            blk = buf[pos:pos + 1024].decode('latin1'); vals += take(blk, min(170, m - len(vals))); pos += 1024
        profs.append((x, y, zd, np.array(vals, dtype=np.int32)))
    return profs
zp = fetch(RAW + 'ChesapeakeCommons/Bay-Bathymetry/master/ChesapeakeBayBathy/3ArcSecond/M130_B90.zip', os.path.join(CACHE, 'M130_B90.zip'))
z = zipfile.ZipFile(zp); dem = [n for n in z.namelist() if n.lower().endswith('.dem')][0]
P = read_usgs_dem(z.read(dem))
x0 = min(p[0] for p in P); y0 = min(p[1] for p in P); ny = max(len(p[3]) for p in P); nx = len(P)
D = np.zeros((ny, nx), dtype=np.float64); V = np.zeros((ny, nx), dtype=bool)
for k, (x, y, zd, v) in enumerate(P):
    col = int(round((x - x0) / 3)); r0 = int(round((y - y0) / 3))
    ok = v > -32000; el = zd + v * 0.01      # elevation (m) relative to MLLW, z resolution 0.01 m
    rows = r0 + np.arange(len(v))
    D[rows[ok], col] = -el[ok]; V[rows[ok], col] = True
D = D[::-1]; V = V[::-1]                      # row 0 = north
dd = np.where(V, np.clip(np.round(np.maximum(D, 0.1) * 10), 1, 65000) + 1, 0)
sz = save16(dd, 'noaa_chesapeake_3s.png')
grids.insert(0, {'file': 'grids/noaa_chesapeake_3s.png', 'kind': 'depth', 'src': SRC_CHES, 'res': 80.0,
                 'lat1': (y0 + 3 * (ny - 1)) / 3600, 'lon0': x0 / 3600, 'dlat': -3 / 3600, 'dlon': 3 / 3600, 'nx': nx, 'ny': ny, 'centre': False})
print('chesapeake', D.shape, sz / 1e6, 'MB')

# ---------------- Narragansett Bay / RI Sound / Block Island Sound: chart depth zones ----------------
import shapefile, pyproj
rp = os.path.join(CACHE, 'rigis'); os.makedirs(rp, exist_ok=True)
for ext in ('shp', 'dbf', 'shx', 'prj'): fetch(RAW + 'NewportDataPortal/RIGIS-bathymetry/master/bathymet/bathymet.' + ext, os.path.join(rp, 'bathymet.' + ext))
sf = shapefile.Reader(os.path.join(rp, 'bathymet'))
trf = pyproj.Transformer.from_crs(pyproj.CRS.from_wkt(open(os.path.join(rp, 'bathymet.prj')).read()), 'EPSG:4326', always_xy=True)
R = 1.5 / 3600; la0, la1, lo0, lo1 = 41.10, 41.88, -71.91, -71.08
gny, gnx = int(round((la1 - la0) / R)), int(round((lo1 - lo0) / R))
from PIL import ImageDraw
zone = Image.new('I', (gnx, gny), -1); dr = ImageDraw.Draw(zone)
recs = sf.records(); shapes = sf.shapes()
def outer_area(sh):
    e = sh.parts[1] if len(sh.parts) > 1 else len(sh.points); q = np.array(sh.points[:e])
    return abs(0.5 * np.sum(q[:, 0] * np.roll(q[:, 1], -1) - np.roll(q[:, 0], -1) * q[:, 1]))
order = sorted(range(len(recs)), key=lambda i: -outer_area(shapes[i]))   # big outer rings first, nested ones (islands, deeper zones) painted over them
for i in order:
    s = shapes[i]; code = recs[i]['GRID_CODE']; parts = list(s.parts) + [len(s.points)]
    for a, b in zip(parts[:-1], parts[1:]):
        pts = np.array(s.points[a:b]); lon, lat = trf.transform(pts[:, 0], pts[:, 1])
        px = (np.array(lon) - lo0) / R; py = (la1 - np.array(lat)) / R
        ring = list(zip(px.tolist(), py.tolist()))
        if len(ring) < 3: continue
        # outer ring with its zone; holes are separate, smaller polygons painted later
        if a == 0: dr.polygon(ring, fill=int(code))
zone = np.array(zone)
FT = 0.3048
lohi = {8: (0, 20), 9: (20, 40), 10: (40, 60), 11: (60, 80), 12: (80, 100), 13: (100, 135)}
depth = np.zeros(zone.shape)
for k, (a, b) in lohi.items():
    inz = zone == k
    if not inz.any(): continue
    shallower = (zone == 0) | ((zone >= 8) & (zone < k))
    deeper = zone > k
    d1 = ndimage.distance_transform_edt(~shallower) if shallower.any() else np.full(zone.shape, 1e4)
    d2 = ndimage.distance_transform_edt(~deeper) if deeper.any() else np.full(zone.shape, 1e4)
    if k == 13: d2 = np.full(zone.shape, 60.0)       # deepest zone: deepen gently away from its edge
    t = d1 / np.maximum(1e-6, d1 + d2)
    lo = max(a, 1.5) if k == 8 else a
    depth[inz] = ((lo + (b - lo) * t) * FT)[inz]
water = zone >= 8
dd = np.where(water, np.clip(np.round(np.maximum(depth, 0.3) * 10), 1, 65000) + 1, 0)
sz = save16(dd, 'rigis_narragansett_bis.png')
grids.insert(0, {'file': 'grids/rigis_narragansett_bis.png', 'kind': 'depth', 'src': SRC_RIGIS, 'res': 45.0,
                 'lat1': la1, 'lon0': lo0, 'dlat': -R, 'dlon': R, 'nx': gnx, 'ny': gny, 'centre': True})
print('rigis', zone.shape, sz / 1e6, 'MB', 'water px', int(water.sum()))

# ---------------- index ----------------
idx['grids'] = grids
idx['lakeSurface'] = {'Lake Michigan': 176.0, 'Lake Huron': 176.0, 'Georgian Bay': 176.0, 'Lake Superior': 183.2,
                      'Lake Saint Clair': 175.0, 'Lake Erie': 174.1, 'Lake Ontario': 74.6}
idx['bathy']['file'] = 'bathy.png'
idx['sources']['bathy'] = 'SRTM30_PLUS 30 arc-second global topography/bathymetry (Becker et al. 2009, Scripps), 4 arc-minute block means'
idx['sources']['grids'] = ('SRTM30_PLUS 30" regional grids (incl. Great Lakes bathymetry); NOAA NOS estuarine bathymetric DEM Chesapeake Bay M130 (3", MLLW); '
                           'RIGIS / NOAA chart depth contours, Narragansett Bay and Block Island Sound (20 ft)')
idx['srcNames'] = {str(SRC_SRTM): 'SRTM30_PLUS 30" bathymetry (Scripps)', str(SRC_CHES): 'NOAA NOS Chesapeake Bay soundings (3" DEM, MLLW)',
                   str(SRC_RIGIS): 'NOAA chart depth contours via RIGIS (20 ft)'}
json.dump(idx, open(os.path.join(OUT, 'index.json'), 'w'), indent=0)
print('grids', len(grids), 'total MB', sum(os.path.getsize(os.path.join(OUT, g['file'])) for g in grids) / 1e6)
