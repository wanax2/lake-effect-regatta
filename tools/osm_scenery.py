#!/usr/bin/env python3
"""Fetch buildings, land use, roads and bridges around every venue from the OpenStreetMap Overpass API and reduce them
to compact per-venue files (run where overpass-api.de is reachable; resumable, stops after `budget` seconds).
usage: osm_scenery.py <dir with ports2.json> [budget_s]  -> writes sNN.json per venue; then tools/build_scenery.py.
ports2.json: [{"name","lat","lon","llat","llon"}...]. Data (c) OpenStreetMap contributors, ODbL 1.0.
Output per venue (metres east/north of the venue reference point, 0.1 m):
  b: small buildings as oriented boxes [e, n, length, width, angle_deg, height, kind]
  B: large or tall buildings as polygons [height, kind, e0, n0, e1, n1, ...]
  l: land-use polygons [class, e0, n0, ...]   r: roads [class, bridge, e0, n0, ...]   names: [[name, e, n]] for clubs."""
import json, urllib.request, urllib.parse, time, os, sys, math
D = sys.argv[1] if len(sys.argv) > 1 else '.'
BUDGET = float(sys.argv[2]) if len(sys.argv) > 2 else 150
T0 = time.time()
ports = json.load(open(os.path.join(D, 'ports2.json')))

def q(query, timeout):
    data = urllib.parse.urlencode({'data': query}).encode()
    req = urllib.request.Request('https://overpass-api.de/api/interpreter', data=data, headers={'User-Agent': 'lfx-scenery-builder/1.0 (sailing game data)'})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r: return json.loads(r.read())
    except Exception as e:
        print('  error', str(e)[:80], flush=True); return None

def dp(pts, tol):  # Douglas-Peucker
    if len(pts) < 3: return pts
    a, b = pts[0], pts[-1]; dx, dy = b[0] - a[0], b[1] - a[1]; L = math.hypot(dx, dy); best, bi = -1, 0
    for i in range(1, len(pts) - 1):
        p = pts[i]
        d = abs((p[0] - a[0]) * dy - (p[1] - a[1]) * dx) / L if L > 1e-9 else math.hypot(p[0] - a[0], p[1] - a[1])
        if d > best: best, bi = d, i
    if best <= tol: return [a, b]
    return dp(pts[:bi + 1], tol)[:-1] + dp(pts[bi:], tol)

def area(pts): return 0.5 * sum(pts[i][0] * pts[(i + 1) % len(pts)][1] - pts[(i + 1) % len(pts)][0] * pts[i][1] for i in range(len(pts)))

def obb(pts):  # min-area box over edge directions -> (cx, cy, length, width, angle)
    best = None
    for i in range(len(pts)):
        a, b = pts[i], pts[(i + 1) % len(pts)]; dx, dy = b[0] - a[0], b[1] - a[1]; L = math.hypot(dx, dy)
        if L < 0.5: continue
        ux, uy = dx / L, dy / L; us = [p[0] * ux + p[1] * uy for p in pts]; vs = [-p[0] * uy + p[1] * ux for p in pts]
        w, h = max(us) - min(us), max(vs) - min(vs)
        if best is None or w * h < best[0]:
            cu, cv = (max(us) + min(us)) / 2, (max(vs) + min(vs)) / 2
            best = (w * h, cu * ux - cv * uy, cu * uy + cv * ux, w, h, math.degrees(math.atan2(uy, ux)))
    if best is None: return None
    _, cx, cy, w, h, ang = best
    if h > w: w, h, ang = h, w, ang + 90
    return cx, cy, w, h, ((ang + 90) % 180) - 90

def num(s):
    try: return float(str(s).replace('m', '').replace(',', '.').split()[0])
    except Exception: return 0.0

BK = {'house': 1, 'detached': 1, 'residential': 1, 'semidetached_house': 1, 'terrace': 1, 'bungalow': 1, 'cabin': 1, 'hut': 1, 'farm': 1,
      'apartments': 2, 'dormitory': 2, 'hotel': 2, 'commercial': 3, 'office': 3, 'retail': 3, 'industrial': 4, 'warehouse': 4, 'hangar': 4, 'factory': 4,
      'church': 5, 'cathedral': 5, 'chapel': 5, 'garage': 6, 'garages': 6, 'shed': 6, 'boathouse': 7, 'school': 3, 'university': 3, 'hospital': 3, 'civic': 3, 'public': 3, 'stadium': 8}
LU = {'forest': 1, 'wood': 1, 'park': 2, 'garden': 2, 'recreation_ground': 2, 'village_green': 2, 'grass': 2, 'meadow': 2, 'residential': 3, 'industrial': 4, 'commercial': 4, 'retail': 4, 'railway': 4,
      'port': 4, 'harbour': 4, 'beach': 5, 'sand': 5, 'wetland': 6, 'farmland': 7, 'farmyard': 7, 'orchard': 7, 'vineyard': 7, 'golf_course': 8, 'pitch': 2, 'scrub': 9, 'heath': 9, 'bare_rock': 10,
      'cemetery': 2, 'nature_reserve': 1, 'construction': 4, 'brownfield': 4, 'quarry': 10}
RC = {'motorway': 1, 'trunk': 1, 'motorway_link': 2, 'trunk_link': 2, 'primary': 2, 'secondary': 3, 'tertiary': 3, 'residential': 4, 'unclassified': 4, 'rail': 5}

def reduce(els, la0, lo0, out):
    kx = 111320.0 * math.cos(math.radians(la0)); ky = 110574.0
    for e in els:
        g = e.get('geometry'); t = e.get('tags', {})
        if not g: continue
        pts = [((n['lon'] - lo0) * kx, (n['lat'] - la0) * ky) for n in g]
        if 'building' in t:
            if len(pts) < 4: continue
            pts = pts[:-1] if pts[0] == pts[-1] else pts
            a = abs(area(pts))
            if a < 22: continue
            h = num(t.get('height', 0)) or num(t.get('building:levels', 0)) * 3.3
            kind = BK.get(t.get('building'), 0)
            nm = t.get('name', '')
            if nm and any(k in nm for k in ('Yacht', 'Sailing', 'Boat Club', 'Rowing', 'Lighthouse')):
                cx = sum(p[0] for p in pts) / len(pts); cy = sum(p[1] for p in pts) / len(pts); out['names'].append([nm, round(cx, 1), round(cy, 1)])
            if a < 700 and h < 20:
                o = obb(pts)
                if o: out['b'].append([round(o[0], 1), round(o[1], 1), round(o[2], 1), round(o[3], 1), round(o[4]), round(h, 1), kind])
            else:
                s = dp(pts + [pts[0]], 1.5)[:-1]
                if len(s) >= 3: out['B'].append([round(h, 1), kind] + [round(v, 1) for p in s for v in p])
        elif 'highway' in t or t.get('railway') == 'rail' or t.get('man_made') == 'bridge':
            c = RC.get(t.get('highway') or ('rail' if t.get('railway') == 'rail' else ''), 0)
            br = 1 if t.get('bridge') and t.get('bridge') != 'no' else 0
            if t.get('man_made') == 'bridge': continue
            if c == 0 or t.get('tunnel') == 'yes': continue
            s = dp(pts, 2.5 if br else 4)
            out['r'].append([c, br] + [round(v, 1) for p in s for v in p])
        else:
            c = LU.get(t.get('landuse') or t.get('natural') or t.get('leisure'), 0)
            if c == 0 or len(pts) < 4: continue
            if abs(area(pts)) < 1500: continue
            s = dp(pts, 8)
            if len(s) >= 4: out['l'].append([c] + [round(v) for p in s for v in p])

def fetch(i, p):
    la0, lo0 = p['lat'], p['lon']; out = {'port': p['name'], 'lat': la0, 'lon': lo0, 'b': [], 'B': [], 'l': [], 'r': [], 'names': []}
    cla, clo = (p['lat'] + p.get('llat', p['lat'])) / 2, (p['lon'] + p.get('llon', p['lon'])) / 2
    dl = 0.027; dn = dl / max(0.2, math.cos(math.radians(la0))) * 1.25
    def tiles(n):
        for a in range(n):
            for b in range(n):
                yield (cla - dl + 2 * dl * a / n, clo - dn + 2 * dn * b / n, cla - dl + 2 * dl * (a + 1) / n, clo - dn + 2 * dn * (b + 1) / n)
    REST = ('way["landuse"](%s);way["natural"~"^(wood|beach|wetland|scrub|sand|bare_rock|heath)$"](%s);way["leisure"~"^(park|golf_course|pitch|nature_reserve|garden)$"](%s);'
            'way["highway"~"^(motorway|trunk|motorway_link|trunk_link|primary|secondary|tertiary|residential|unclassified)$"](%s);way["railway"="rail"]["bridge"](%s);')
    for n in (1, 2, 3):   # one request for everything; split into tiles only if the server keeps refusing
        ok = True
        for k in ('b', 'B', 'l', 'r', 'names'): out[k] = []
        for bb in tiles(n):
            bs = '%f,%f,%f,%f' % bb; r = None
            for attempt in range(2):
                r = q('[out:json][timeout:120];(way["building"](%s);' % bs + REST % ((bs,) * 5) + ');out geom qt;', 100)
                if r is not None: break
                time.sleep(10)
            if r is None: ok = False; break
            reduce(r.get('elements', []), la0, lo0, out); time.sleep(1.5)
        if ok: break
    if not ok: return None
    return out

first = [i for i, p in enumerate(ports) if any(k in p['name'] for k in ('Buffalo', 'Royal Canadian', 'Rochester', 'Ithaca', 'Chicago', 'New York Yacht'))]
order = first + [i for i in range(len(ports)) if i not in first]   # home waters first: ports are listed Great Lakes / NY lakes, then US coast, then world
for i in order:
    outp = os.path.join(D, 's%02d.json' % i)
    if os.path.exists(outp): continue
    failp = os.path.join(D, 's%02d.fail' % i)
    if os.path.exists(failp) and not os.environ.get('RETRY'): continue   # failed before (server busy or area too big): leave for a RETRY=1 pass
    if time.time() - T0 > BUDGET: print('budget reached'); break
    t = time.time(); o = fetch(i, ports[i])
    if o is None: print('FAIL', i, ports[i]['name'], flush=True); open(failp, 'w').write('x'); time.sleep(5); continue
    json.dump(o, open(outp, 'w'), separators=(',', ':'))
    print(i, ports[i]['name'], len(o['b']), len(o['B']), len(o['l']), len(o['r']), '%.0fs' % (time.time() - t), os.path.getsize(outp), flush=True)
    time.sleep(2)
print('done' if all(os.path.exists(os.path.join(D, 's%02d.json' % i)) for i in order) else 'more to do')
