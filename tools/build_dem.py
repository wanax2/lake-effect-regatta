# Build data/dem/: Copernicus GLO-30 DSM tiles downsampled to 4 arc-seconds (~120 m N-S, ~90 m E-W) for the
# terrain-aware wind model. Per output cell we keep
#   * the surface height (mean of the 30 m DSM pixels + 0.5 sd): ground + trees + buildings, metres above EGM2008
#   * an aerodynamic roughness length z0 from the small-scale relief inside the cell (trees, buildings),
#     z0 ~ 0.15 * 2*sd(high-pass), log-coded in 8 bits (0.0002 .. 2 m)
# Source: Copernicus DEM GLO-30, https://copernicus-dem-30m.s3.amazonaws.com/ (ESA / DLR / Airbus, Copernicus licence)
# Usage: python3 tools/build_dem.py [cache_dir]      (tile list from tools/dem_tiles.py)
#        python3 tools/build_dem.py <cache_dir> 44,-70 ...   adds or replaces just those tiles (LFX_DEM_OUT=<dir> writes there)
import os, sys, subprocess, urllib.request, json, math
import numpy as np, tifffile
from scipy import ndimage
from PIL import Image
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
cache = sys.argv[1] if len(sys.argv) > 1 else '/tmp/T/dem'
os.makedirs(cache, exist_ok=True); out = os.environ.get('LFX_DEM_OUT') or os.path.join(root, 'data/dem'); os.makedirs(out, exist_ok=True)
some = len(sys.argv) > 2
if some: tiles = [tuple(map(int, t.split(','))) for t in sys.argv[2:]]   # e.g. 42,-77
else: tiles = [tuple(map(int, l.split())) for l in subprocess.check_output([sys.executable, os.path.join(root, 'tools/dem_tiles.py')]).decode().split('\n') if l.strip()]
F = 4; Z0MIN, Z0MAX = 0.0002, 2.0
def name(la, lo): return 'Copernicus_DSM_COG_10_%s%02d_00_%s%03d_00_DEM' % ('N' if la >= 0 else 'S', abs(la), 'E' if lo >= 0 else 'W', abs(lo))
index = []
for la, lo in tiles:
    nm = name(la, lo); f = os.path.join(cache, nm + '.tif'); tag = '%s%02d%s%03d' % ('N' if la >= 0 else 'S', abs(la), 'E' if lo >= 0 else 'W', abs(lo))
    if not os.path.exists(f):
        url = 'https://copernicus-dem-30m.s3.amazonaws.com/%s/%s.tif' % (nm, nm)
        try: urllib.request.urlretrieve(url, f + '.part'); os.rename(f + '.part', f)
        except Exception as e: print(tag, 'no tile (open water):', e); continue
    fw = os.path.join(cache, nm + '_WBM.tif')
    if not os.path.exists(fw):
        urllib.request.urlretrieve('https://copernicus-dem-30m.s3.amazonaws.com/%s/AUXFILES/%s.tif' % (nm, nm.replace('_DEM', '_WBM')), fw)
    a = tifffile.imread(f).astype(np.float32)
    H, W = a.shape   # 3600 rows; columns 3600 below 50N (fewer further north)
    h2, w2 = H // F, W // F
    b = a[:h2 * F, :w2 * F].reshape(h2, F, w2, F)
    mean = b.mean(axis=(1, 3))
    # high-pass: deviation of each 30 m pixel from its 3x3 neighbourhood mean (removes the terrain slope)
    p = np.pad(a, 1, mode='edge'); sm = sum(p[1 + i:1 + i + H, 1 + j:1 + j + W] for i in (-1, 0, 1) for j in (-1, 0, 1)) / 9.0
    hp = (a - sm)[:h2 * F, :w2 * F].reshape(h2, F, w2, F)
    sd = np.sqrt((hp ** 2).mean(axis=(1, 3)))
    surf = mean + 0.5 * b.std(axis=(1, 3)).clip(0, 8)
    z0 = np.clip(0.3 * sd, Z0MIN, Z0MAX); z0[sd < 0.05] = Z0MIN   # flattened water bodies
    # only the land within ~15 km of water matters for the wind on the water: blank the rest (0 = no data)
    wbm = tifffile.imread(fw)[:h2 * F, :w2 * F].reshape(h2, F, w2, F).max(axis=(1, 3)) > 0
    lab, n = ndimage.label(wbm)   # sailable water only: bodies bigger than ~3 km2 (no ponds or creeks)
    if n: sizes = ndimage.sum(np.ones_like(lab), lab, range(1, n + 1)); big = np.isin(lab, 1 + np.nonzero(sizes > 280)[0])
    else: big = wbm
    far = ndimage.distance_transform_edt(~big) * (111000.0 / 900) > 10000 if big.any() else np.ones_like(wbm)
    hz = np.clip(np.round((surf + 100) * 2), 1, 65535).astype(np.uint16); hz[far] = 0
    zq = np.clip(np.round(31 * np.log(z0 / Z0MIN) / np.log(Z0MAX / Z0MIN)), 0, 31)
    zc = np.round(zq * 255 / 31).astype(np.uint8); zc[far] = 0
    Image.fromarray(hz).save(os.path.join(out, tag + '_h.png'), optimize=True)
    Image.fromarray(zc).save(os.path.join(out, tag + '_z.png'), optimize=True)
    index.append({'tag': tag, 'lat': la, 'lon': lo, 'w': w2, 'h': h2})
    if far.all(): print(tag, 'no water nearby: skipped'); index.pop(); os.remove(os.path.join(out, tag + '_h.png')); os.remove(os.path.join(out, tag + '_z.png')); continue
    print(tag, w2, h2, '%.0f..%.0f m' % (surf.min(), surf.max()), 'z0 median %.3f' % float(np.median(z0)), flush=True)
ip = os.path.join(out, 'index.json')
if some and os.path.exists(ip):   # keep the tiles that were not rebuilt
    done = set(t['tag'] for t in index); index = sorted([t for t in json.load(open(ip))['tiles'] if t['tag'] not in done] + index, key=lambda t: (t['lat'], t['lon']))
json.dump({'note': 'Copernicus DEM GLO-30 (DSM: ground + trees + buildings), resampled to 4 arc-seconds by tools/build_dem.py. Height PNG: uint16 (h+100)*2 (0 = no data, far from water) m above EGM2008; z0 PNG: 0.0002*(1e4)^(v/255) m.',
           'attribution': 'Copernicus DEM - GLO-30, (c) DLR e.V. 2010-2014 and (c) Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved.',
           'source': 'https://copernicus-dem-30m.s3.amazonaws.com/', 'cellArcSec': 4, 'tiles': index}, open(os.path.join(out, 'index.json'), 'w'), indent=0)
