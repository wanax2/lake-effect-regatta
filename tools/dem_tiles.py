# List the 1x1 degree Copernicus DEM tiles the terrain-wind model needs: every Great Lakes / Finger Lakes /
# US East Coast venue (ports +- ~12 km) and the near-shore parts of the distance-race routes.
import json, re, math, sys, os
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
w = json.load(open(os.path.join(root, 'data/world.json'))); wi = json.load(open(os.path.join(root, 'data/world/index.json')))
lat0, lon0, kx, kz = w['lat0'], w['lon0'], w['kx'], w['kz']
pts = []
for p in w['ports']: pts.append((lat0 - p['z'] / kz, lon0 + p['x'] / kx, 0.13))
US = ('Narragansett', 'Chesapeake', 'Block Island', 'Long Island', 'Bermuda', 'Lake Michigan', 'Lake Huron')
for p in wi['ports']:
    if any(k in (p.get('lake') or '') for k in US): pts.append((p['lat'], p['lon'], 0.13))
src = open(os.path.join(root, 'src/race.cpp')).read()
for m in re.finditer(r'\{\{(-?\d+\.\d+), (-?\d+\.\d+)\}(?:, \{-?\d+\.\d+, -?\d+\.\d+\})*\}', src):
    for a, b in re.findall(r'\{(-?\d+\.\d+), (-?\d+\.\d+)\}', m.group(0)):
        la, lo = float(a), float(b)
        if 30 < la < 47 and -90 < lo < -60: pts.append((la, lo, 0.06))
tiles = set()
for la, lo, r in pts:
    for dla in (-r, 0, r):
        for dlo in (-r * 1.3, 0, r * 1.3):
            tiles.add((math.floor(la + dla), math.floor(lo + dlo)))
for t in sorted(tiles): print('%d %d' % t)
