#!/usr/bin/env python3
"""Pack the per-venue OpenStreetMap scenery files written by tools/osm_scenery.py into data/scenery/.
usage: build_scenery.py <dir with sNN.json> [data/scenery]. Each venue becomes a zlib-compressed JSON (<slug>.z) and
index.json maps the venue name to its file. Data (c) OpenStreetMap contributors, ODbL 1.0."""
import json, zlib, os, sys, re, glob
src = sys.argv[1]; out = sys.argv[2] if len(sys.argv) > 2 else 'data/scenery'
os.makedirs(out, exist_ok=True); venues = []; total = 0
for f in sorted(glob.glob(os.path.join(src, 's[0-9][0-9].json'))):
    d = json.load(open(f)); name = d['port']
    slug = re.sub(r'[^a-z0-9]+', '_', name.lower()).strip('_')[:40]
    raw = json.dumps({k: d[k] for k in ('lat', 'lon', 'b', 'B', 'l', 'r', 'names')}, separators=(',', ':')).encode()
    z = zlib.compress(raw, 9); open(os.path.join(out, slug + '.z'), 'wb').write(z); total += len(z)
    venues.append({'name': name, 'file': slug + '.z', 'buildings': len(d['b']) + len(d['B']), 'roads': len(d['r'])})
    print('%-40s %6d buildings %5d land %5d roads %8d bytes' % (name[:40], len(d['b']) + len(d['B']), len(d['l']), len(d['r']), len(z)))
json.dump({'note': 'Buildings, land use, roads and bridges (c) OpenStreetMap contributors, ODbL 1.0', 'venues': venues}, open(os.path.join(out, 'index.json'), 'w'), indent=0)
print(len(venues), 'venues', total, 'bytes')
