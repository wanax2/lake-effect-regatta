#!/usr/bin/env python3
"""Fetch harbour structures around every venue from the OpenStreetMap Overpass API (run where overpass-api.de is reachable).
usage: osm_fetch.py <dir with ports.json> [start] [end]  -> writes pNN.json per venue; then tools/build_harbours.py <dir>.
ports.json: [{"name","lat","lon"}...] (dump the game's ports). Data (c) OpenStreetMap contributors, ODbL 1.0."""
import json, urllib.request, urllib.parse, time, os, sys
D = sys.argv[1] if len(sys.argv) > 1 else '.'
ports = json.load(open(os.path.join(D, 'ports.json')))
start = int(sys.argv[2]) if len(sys.argv) > 2 else 0
end = int(sys.argv[3]) if len(sys.argv) > 3 else len(ports)
def q(query):
    data = urllib.parse.urlencode({'data': query}).encode()
    req = urllib.request.Request('https://overpass-api.de/api/interpreter', data=data, headers={'User-Agent': 'lfx-harbour-builder/1.0 (sailing game data)'})
    for attempt in range(3):
        try:
            with urllib.request.urlopen(req, timeout=75) as r: return json.loads(r.read())
        except Exception as e:
            print('retry', e, flush=True); time.sleep(4)
    return None
for i in range(start, end):
    p = ports[i]; out = os.path.join(D, 'p%02d.json' % i)
    if os.path.exists(out): continue
    la, lo = p['lat'], p['lon']; dl, dn = 0.045, 0.06
    bb = '%f,%f,%f,%f' % (la - dl, lo - dn, la + dl, lo + dn)
    query = ('[out:json][timeout:60];('
             'way["man_made"~"^(breakwater|pier|groyne|quay)$"](%s);'
             'way["barrier"="wall"]["wall"="seawall"](%s);'
             'way["man_made"="embankment"](%s);'
             'way["leisure"="marina"](%s);'
             'nwr["leisure"="sailing_club"](%s);'
             'nwr["club"="sailing"](%s);'
             'nwr["name"~"Yacht Club|Sailing Club|Boat Club|Yacht Squadron"](%s);'
             'way["man_made"="lighthouse"](%s);node["man_made"="lighthouse"](%s);'
             ');out geom qt;') % ((bb,) * 9)
    r = q(query)
    if r is None: print('FAIL', i, p['name'], flush=True); continue
    els = []
    for e in r.get('elements', []):
        t = e.get('tags', {}); g = e.get('geometry'); c = None
        if e['type'] == 'node': c = [e['lat'], e['lon']]
        elif 'bounds' in e: b = e['bounds']; c = [(b['minlat'] + b['maxlat']) / 2, (b['minlon'] + b['maxlon']) / 2]
        keep = {k: t[k] for k in ('man_made', 'barrier', 'wall', 'leisure', 'club', 'name', 'width', 'area', 'height', 'surface', 'building', 'floating') if k in t}
        geom = [[round(n['lat'], 6), round(n['lon'], 6)] for n in g] if g else None
        els.append({'type': e['type'], 'id': e['id'], 'tags': keep, 'c': c, 'g': geom})
    json.dump({'port': p, 'elements': els}, open(out, 'w'))
    print(i, p['name'], len(els), flush=True)
    time.sleep(1)
