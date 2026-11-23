#!/usr/bin/env python3
"""Build data/harbours.json from per-venue OpenStreetMap Overpass extracts (p??.json made by the device-side fetcher).
Keeps breakwaters, piers (incl. marina docks), groynes, quays, seawalls, marinas and lighthouses near each venue.
Data (c) OpenStreetMap contributors, ODbL 1.0."""
import json, glob, sys, os
src = sys.argv[1] if len(sys.argv) > 1 else '/tmp/osmraw'
out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), '..', 'data', 'harbours.json')
seen = set(); feats = []; lights = []; clubs = []
def width(t, default):
    w = t.get('width', '')
    try: return max(1.0, min(40.0, float(w.replace('m', '').strip())))
    except Exception: return default
for f in sorted(glob.glob(os.path.join(src, 'p[0-9]*.json'))):
    d = json.load(open(f))
    for e in d['elements']:
        key = (e['type'], e['id'])
        if key in seen: continue
        seen.add(key); t = e['tags']; g = e.get('g')
        mm = t.get('man_made'); typ = None
        if mm in ('breakwater', 'pier', 'groyne', 'quay'): typ = mm
        elif t.get('barrier') == 'wall' and t.get('wall') == 'seawall': typ = 'seawall'
        elif t.get('leisure') == 'marina' and g: typ = 'marina'
        if mm == 'lighthouse' and e.get('c'): lights.append({'n': t.get('name', ''), 'p': [round(e['c'][0], 6), round(e['c'][1], 6)]}); continue
        n = t.get('name', '')
        if (t.get('leisure') == 'sailing_club' or t.get('club') in ('sailing', 'sport', 'yachting') or any(k in n for k in ('Yacht Club', 'Sailing Club', 'Boat Club', 'Yacht Squadron'))) and e.get('c'):
            clubs.append({'n': n, 'p': [round(e['c'][0], 6), round(e['c'][1], 6)], 'k': t.get('leisure') or t.get('club') or ''})
        if not typ or not g or len(g) < 2: continue
        default = {'breakwater': 12, 'pier': 2.5, 'groyne': 6, 'quay': 3, 'seawall': 1.5, 'marina': 0}[typ]
        if typ == 'pier' and t.get('floating') == 'yes': default = 2.2
        pts = [[round(p[0], 6), round(p[1], 6)] for p in g]
        fe = {'t': typ, 'p': pts}
        w = width(t, default)
        if w != default or typ != 'marina': fe['w'] = w
        if n: fe['n'] = n
        if t.get('area') == 'yes' or (typ == 'pier' and pts[0] == pts[-1] and len(pts) > 3): fe['area'] = 1
        feats.append(fe)
json.dump({'note': 'Harbour structures from OpenStreetMap (c) OpenStreetMap contributors, ODbL 1.0', 'features': feats, 'lights': lights, 'clubs': clubs}, open(out, 'w'), separators=(',', ':'))
print(len(feats), 'features', len(lights), 'lights', len(clubs), 'clubs ->', out, os.path.getsize(out), 'bytes')
