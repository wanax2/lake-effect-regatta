#!/usr/bin/env python3
"""Build data/boats.json from the research JSON (class sites, ORC certificates, PN/PHRF lists) plus
documented estimates for anything the research could not find. Run from the project root:
    python3 tools/make_boats.py [research_dir]
Calibration values (cal) already present in data/boats.json are preserved so re-running does not lose a fit."""
import json, math, os, sys

RES = sys.argv[1] if len(sys.argv) > 1 else '/home/claude/research'
OUT = 'data/boats.json'

def load(n):
    p = os.path.join(RES, n)
    return json.load(open(p)) if os.path.exists(p) else []

din = {b['name']: b for b in load('dinghies.json')}
kel = {b['name']: b for b in load('keelboats.json')}
jbt = {b['boat'].split(' (')[0]: b for b in load('jboats.json')}

def pick(v, est, estimated, key):
    """research value if present, else the estimate (recorded in `estimated`)."""
    if isinstance(v, list) and v and all(isinstance(x, (int, float)) for x in v): v = sum(v) / len(v)
    if v is None or v == 0:
        estimated.append(key); return est
    return v

def orc_targets_k(p):
    if not p: return None
    t = {'source': p.get('source'), 'tws': p['tws_kn'], 'beat_angle': p.get('beat_angle_deg'), 'beat_vmg': p.get('beat_vmg_kn'),
         'run_vmg': p.get('run_vmg_kn'), 'gybe_angle': p.get('gybe_angle_deg'), 'bsp': {}}
    for a, row in (p.get('boat_speed_by_twa_kn') or {}).items(): t['bsp'][a] = row
    return t

def orc_targets_j(p):
    if not p or not p.get('targets'): return None
    T = p['targets']
    t = {'source': p.get('source'), 'tws': [x['tws_kn'] for x in T], 'beat_angle': [x.get('beat_angle_deg') for x in T],
         'beat_vmg': [x.get('beat_vmg_kn') for x in T], 'run_vmg': [x.get('run_vmg_kn') for x in T], 'gybe_angle': [x.get('gybe_angle_deg') for x in T], 'bsp': {}}
    for a in ('60', '90', '120'):
        row = [x.get('reach_%s_kn' % a) for x in T]
        if any(v is not None for v in row): t['bsp'][a] = row
    return t

# ILCA 7 reference targets (flat water, good sailor). Built from Day et al. 2017 (VPP: best VMG at 40-46 deg TWA),
# GNSS race studies (2.3 kn mean upwind VMG incl. manoeuvres in 4-8 kn) and class lore (4.6-5 kn upwind at 12 kn,
# 10+ kn reaching in 15-20 kn). Everything else without an ORC polar is scaled from this by D-PN.
ILCA7_TARGETS = {'source': 'Lake Effect estimate for ILCA 7 (Day et al. 2017 VPP angles, GNSS race VMGs, class figures)',
                 'tws': [6, 8, 10, 12, 14, 16, 20],
                 'beat_angle': [45, 44, 43, 43, 43.5, 44, 45], 'beat_vmg': [2.4, 2.95, 3.3, 3.5, 3.6, 3.64, 3.6],
                 'run_vmg': [2.95, 3.6, 4.15, 4.7, 5.3, 5.9, 6.6], 'gybe_angle': [160, 165, 170, 172, 172, 172, 168],
                 # (alpha 38: reaching speeds in a breeze brought down to what Laser sailors log - about 12 knots at
                 # best in 20, 13-14 in 25 - and a broad-reach row added so the calibration sees the planing peak)
                 'bsp': {'90': [4.0, 4.9, 5.8, 6.8, 7.8, 8.8, 10.4], '120': [None, None, None, None, None, 7.6, 11.6]}}

# Spray and pressure drag on the plane (hull.planeDrag), where a class needs other than its kind's default in
# physics.cpp: prams and old heavy shapes pay more, the modern light singlehanders less.
PLANE_DRAG = {'optimist': 0.022, 'sunfish': 0.0045, 'comet': 0.006, 'thistle': 0.0042, 'rsaero7': 0.0022, 'melges14': 0.0022, 'viper640': 0.0020}

# ---------------------------------------------------------------- class table
# Each entry: research key, our id, group, rig, hull type, plus estimates for fields research lacks.
# Foils: span (m below canoe body), mean chord (m), x (m from mid-LWL, + forward). Crew arm: hike min/max (m from CL).
B = []
def add(**k): B.append(k)

# ---- dinghies ----
add(id='ilca7', aliases=['dinghy', 'laser'], src=('d', 'ILCA 7'), name='ILCA 7 (Laser)', group='dinghy', rig='cat', hull='planing',
    desc='The Laser: 4.2 m single-hander, Olympic class. Hike hard upwind, planes and surfs downwind.', crew=1, crewMass=82,
    P=5.13, E=2.74, mast=6.1, freeboard=0.33, board=('dagger', 0.68, 0.30, 0.15), rudder=(0.62, 0.20, -1.85), hike=(-0.2, 1.05), cp=0.55,
    color=0xf2f4f5, deck=0xe9eaea, dpn=91.1, targets=ILCA7_TARGETS)
add(id='ilca6', src=('d', 'ILCA 6'), name='ILCA 6 (Radial)', group='dinghy', rig='cat', hull='planing',
    desc='Laser hull with the smaller Radial rig. Olympic women\'s class; easier to hold down in a breeze.', crew=1, crewMass=68,
    P=4.47, E=2.72, mast=5.6, freeboard=0.33, board=('dagger', 0.68, 0.30, 0.15), rudder=(0.62, 0.20, -1.85), hike=(-0.2, 1.0), cp=0.55,
    color=0xf2f4f5, deck=0xe9eaea, dpn=96.7, ratingNote='D-PN 96.7')
add(id='ilca4', src=('d', 'ILCA 4'), name='ILCA 4', group='dinghy', rig='cat', hull='planing',
    desc='Laser hull with the smallest rig, for youth sailors.', crew=1, crewMass=55,
    P=4.0, E=2.5, mast=5.1, freeboard=0.33, board=('dagger', 0.68, 0.30, 0.15), rudder=(0.62, 0.20, -1.85), hike=(-0.2, 0.95), cp=0.55,
    color=0xf2f4f5, deck=0xe9eaea, dpn=100.6, ratingNote='D-PN estimated from RYA PN ratio (US table 95.4 is inconsistent)')
add(id='sunfish', src=('d', 'Sunfish'), name='Sunfish', group='dinghy', rig='lateen', hull='planing',
    desc='America\'s board-boat classic: flat deck, lateen rig on two spars, footwell cockpit.', crew=1, crewMass=75,
    P=4.5, E=4.5, mast=3.05, freeboard=0.28, board=('dagger', 0.78, 0.32, 0.1), rudder=(0.45, 0.20, -1.9), hike=(-0.2, 0.95), cp=0.56,
    color=0xf6f2e6, deck=0xf6f2e6, sailColor=0xf3f0ea, dpn=99.6)
add(id='melges14', src=('d', 'Melges 14'), name='Melges 14', group='dinghy', rig='cat', hull='planing',
    desc='Modern single-hander from Melges: wide, stable, fast reaching. Three rig sizes; this is the full rig.', crew=1, crewMass=80,
    P=5.6, E=2.6, mast=6.5, freeboard=0.38, lwl=3.95, board=('dagger', 1.05, 0.26, 0.2), rudder=(0.8, 0.20, -1.95), hike=(-0.2, 1.1), cp=0.55,
    color=0xffffff, deck=0xdfe6ea, dpn=88.0, ratingNote='D-PN estimated (no published rating)')
add(id='melges15', src=('d', 'Melges 15'), name='Melges 15', group='dinghy', rig='sloop', hull='planing', kite='asym',
    desc='Two-person Melges dinghy with an asymmetric spinnaker. Built for high-school, college and family racing.', crew=2, crewMass=140,
    P=5.5, E=2.4, I=5.0, J=1.45, mast=6.6, freeboard=0.40, lwl=4.2, board=('dagger', 0.70, 0.30, 0.2), rudder=(0.7, 0.22, -2.1), hike=(-0.2, 1.0), cp=0.55,
    bowsprit=1.1, color=0xffffff, deck=0xd4dde2, dpn=86.0)
add(id='lightning', src=('d', 'Lightning'), name='Lightning', group='dinghy', rig='sloop', hull='semi', kite='sym',
    desc='19 ft three-person centreboarder, huge on New York lakes since 1938. Heavy, stable, races with a symmetric kite.', crew=3, crewMass=222,
    P=6.4, E=3.0, I=6.0, J=1.95, mast=7.98, freeboard=0.55, board=('centre', 1.15, 0.50, 0.25), rudder=(0.7, 0.30, -2.55), hike=(0.0, 0.85), cp=0.56,
    color=0x1b3a5c, deck=0xe8e2d0, dpn=87.0)
add(id='thistle', src=('d', 'Thistle'), name='Thistle', group='dinghy', rig='sloop', hull='planing', kite='sym',
    desc='Sandy Douglass\'s 17 ft rounded-hull three-person boat; light and lively, planes early.', crew=3, crewMass=210,
    P=6.1, E=3.1, I=5.6, J=1.6, mast=7.47, freeboard=0.48, lwl=4.6, board=('centre', 1.05, 0.45, 0.2), rudder=(0.65, 0.28, -2.3), hike=(0.0, 0.85), cp=0.56,
    color=0x7a1f2b, deck=0xd9c7a3, dpn=83.0, ratingNote='LWL estimated (source gave LWL = LOA)')
add(id='snipe', src=('d', 'Snipe'), name='Snipe', group='dinghy', rig='sloop', hull='semi',
    desc='Two-person hard-chine classic, raced worldwide since 1931. No spinnaker; serious sailing, serious fun.', crew=2, crewMass=137,
    P=4.8, E=2.55, I=4.6, J=1.5, mainA=8.5, jibA=3.1, mast=6.48, freeboard=0.42, board=('dagger', 0.80, 0.35, 0.15), rudder=(0.6, 0.25, -2.1), hike=(-0.1, 0.95), cp=0.56,
    color=0xe8e8e8, deck=0xc9b28a, dpn=91.9)
add(id='flyingscot', src=('d', 'Flying Scot'), name='Flying Scot', group='dinghy', rig='sloop', hull='semi', kite='sym',
    desc='Roomy, stable 19 ft family racer with a big spinnaker. Thousands sail on inland lakes.', crew=2, crewMass=170,
    P=6.3, E=3.2, I=5.7, J=1.8, mast=7.8, freeboard=0.58, board=('centre', 1.00, 0.55, 0.3), rudder=(0.65, 0.30, -2.6), hike=(0.0, 0.8), cp=0.57,
    color=0xf0ede4, deck=0xe2d8bf, dpn=89.6)
add(id='comet', src=('d', 'Comet'), name='Comet', group='dinghy', rig='sloop', hull='planing',
    desc='16 ft two-person hard-chine dinghy from 1932, still raced on Atlantic-coast and NY lake fleets.', crew=2, crewMass=136,
    P=5.0, E=2.5, I=4.4, J=1.2, mast=6.22, freeboard=0.40, board=('centre', 0.75, 0.35, 0.15), rudder=(0.55, 0.22, -2.15), hike=(-0.1, 0.95), cp=0.56,
    color=0x274b7a, deck=0xd6c39a, dpn=91.7, ratingNote='board draft estimated (research 0.53 m looked like board-up)')
add(id='optimist', src=('d', 'Optimist'), name='Optimist', group='dinghy', rig='sprit', hull='planing',
    desc='The pram every junior learns in: 2.3 m, sprit rig, sailed by kids up to 15.', crew=1, crewMass=45,
    P=2.25, E=2.0, mast=2.3, freeboard=0.32, board=('dagger', 0.75, 0.285, 0.05), rudder=(0.5, 0.22, -1.05), hike=(-0.1, 0.75), cp=0.6,
    color=0xf7f7f2, deck=0xf7f7f2, dpn=123.6)
add(id='club420', src=('d', 'Club 420'), name='Club 420', group='dinghy', rig='sloop', hull='planing', kite='sym', trapeze=1,
    desc='The junior and high-school two-person trainer: jib, spinnaker and a trapeze for the crew.', crew=2, crewMass=125,
    P=5.2, E=2.15, I=4.7, J=1.35, mast=6.26, freeboard=0.40, lwl=3.9, board=('centre', 0.80, 0.35, 0.15), rudder=(0.65, 0.22, -1.95), hike=(-0.1, 1.25), cp=0.55,
    color=0xffffff, deck=0xdde3e8, dpn=97.6)
add(id='rsaero7', src=('d', 'RS Aero 7'), name='RS Aero 7', group='dinghy', rig='cat', hull='planing',
    desc='Ultralight carbon-rigged single-hander (30 kg hull). Accelerates like nothing else in a puff.', crew=1, crewMass=75,
    P=5.45, E=2.45, mast=6.0, freeboard=0.32, lwl=3.85, board=('dagger', 0.80, 0.25, 0.15), rudder=(0.65, 0.18, -1.85), hike=(-0.2, 1.05), cp=0.54,
    color=0xf4f4f4, deck=0x2b2f33, dpn=87.7, ratingNote='D-PN estimated from RYA PN 1062')
add(id='finn', src=('d', 'Finn'), name='Finn', group='dinghy', rig='cat', hull='semi',
    desc='Heavyweight Olympic single-hander (1952-2020): big bendy mast, free pumping above 10 kn.', crew=1, crewMass=95,
    P=6.0, E=3.15, mast=6.56, freeboard=0.42, board=('centre', 0.75, 0.55, 0.2), rudder=(0.6, 0.28, -2.05), hike=(-0.2, 1.1), cp=0.56,
    color=0xe9e1cc, deck=0xb98a4e, dpn=90.1)
add(id='hobie16', src=('d', 'Hobie 16'), name='Hobie 16', group='multihull', rig='sloop', hull='cat', trapeze=2,
    desc='The beach catamaran: twin banana hulls, no boards, both crew on trapeze. Flies a hull at 12 knots.', crew=2, crewMass=150,
    P=7.3, E=2.4, I=6.6, J=2.1, mast=8.07, freeboard=0.55, lwl=4.6, hullSep=2.05, hullBeam=0.38, board=('hull', 0.32, 1.6, 0.0), rudder=(0.6, 0.22, -2.3),
    hike=(0.3, 2.3), cp=0.6, color=0xf2f2f2, deck=0x2e8bc0, dpn=76.0)

# ---- keelboats ----
def kb(**k): k.setdefault('group', 'keelboat'); add(**k)
kb(id='j22', src=('k', 'J/22'), name='J/22', rig='sloop', hull='displacement', kite='sym',
   desc='22 ft one-design, a world-championship class and a match-racing favourite. Three crew.', crew=3, crewMass=290,
   freeboard=0.75, keel=('fin', 0.92, 0.85, 0.15), rudder=(1.0, 0.36, -2.6), hike=(0.3, 1.25), color=0xf3f3ef, deck=0xe3e1d8, phrf=177)
kb(id='j24', src=('k', 'J/24'), name='J/24', rig='sloop', hull='displacement', kite='sym', jibKind='genoa',
   desc='The best-selling keelboat ever. 24 ft, five crew, symmetric spinnaker; fleets all around Lake Ontario.', crew=5, crewMass=400,
   freeboard=0.80, keel=('fin', 0.95, 1.05, 0.2), rudder=(1.1, 0.40, -2.75), hike=(0.3, 1.3), color=0xf6f6f2, deck=0xe2e0d6, phrf=171)
kb(id='j70', aliases=['sportboat'], src=('k', 'J/70'), name='J/70', rig='sloop', hull='planing', kite='asym',
   desc='22 ft sportboat with a bowsprit and asymmetric kite. Largest keelboat class in the world; planes downwind.', crew=4, crewMass=340,
   freeboard=0.70, keel=('bulb', 1.15, 0.45, 0.15), rudder=(0.95, 0.33, -2.75), hike=(0.3, 1.3), color=0x1d3b64, deck=0xdfe3e6, phrf=111)
kb(id='j80', src=('k', 'J/80'), name='J/80', rig='sloop', hull='semi', kite='asym',
   desc='26 ft sportboat, the J/70\'s bigger sister. Four crew, asymmetric on a sprit.', crew=4, crewMass=350,
   freeboard=0.80, keel=('bulb', 1.15, 0.60, 0.2), rudder=(1.0, 0.38, -3.05), hike=(0.3, 1.35), color=0xe9edf0, deck=0xd9dadc, phrf=117)
kb(id='tartan10', src=('k', 'Tartan 10'), name='Tartan 10', rig='sloop', hull='displacement', kite='sym', kiteA=60.0, jibKind='genoa', genoaA=30.0,
   desc='33 ft Sparkman & Stephens one-design: the Great Lakes\' classic big-fleet racer.', crew=6, crewMass=510,
   freeboard=0.95, keel=('fin', 1.35, 1.0, 0.2), rudder=(1.25, 0.45, -3.6), hike=(0.2, 1.35), color=0xf1efe7, deck=0xd8d2c2, phrf=126)
kb(id='shark24', src=('k', 'Shark 24'), name='Shark 24', rig='sloop', hull='semi', kite='sym',
   desc='Canadian 24 ft classic from 1959 that surfs downwind; strong fleets in Ontario.', crew=3, crewMass=255,
   freeboard=0.65, keel=('fin', 0.72, 1.15, 0.2), rudder=(0.9, 0.35, -2.9), hike=(0.3, 1.2), color=0xe3e7ea, deck=0xd5d0c2, phrf=213,
   handicapRef='j22')
kb(id='etchells', src=('k', 'Etchells'), name='Etchells', rig='sloop', hull='displacement', kite='sym',
   desc='30 ft long-keel one-design: narrow, wet, beautiful upwind. A world-class fleet.', crew=3, crewMass=285,
   freeboard=0.62, keel=('fin', 0.85, 1.9, 0.3), rudder=(0.9, 0.42, -2.9), hike=(0.25, 1.15), color=0x274155, deck=0xd9d1bd, phrf=117)
kb(id='sonar', src=('k', 'Sonar'), name='Sonar', rig='sloop', hull='displacement', kite='sym',
   desc='23 ft day-racer and Paralympic keelboat; one builder is in Rochester on the Genesee.', crew=3, crewMass=255,
   freeboard=0.70, keel=('fin', 0.85, 1.1, 0.2), rudder=(0.9, 0.36, -2.6), hike=(0.25, 1.2), color=0xf2f2ee, deck=0xc8cdd2, phrf=171)
kb(id='viper640', src=('k', 'Viper 640'), name='Viper 640', rig='sloop', hull='planing', kite='asym',
   desc='Ultra-light 21 ft trailerable sportboat (340 kg) that planes in 12 knots; crew of three.', crew=3, crewMass=240,
   freeboard=0.60, keel=('bulb', 1.15, 0.35, 0.15), rudder=(0.9, 0.28, -2.6), hike=(0.3, 1.35), color=0xffffff, deck=0x3a4048, phrf=99,
   handicapRef='j70')
kb(id='melges20', src=('k', 'Melges 20'), name='Melges 20', rig='sloop', hull='planing', kite='asym', lwl=5.6, I=7.6, J=2.2, P=8.1, E=3.3, ballast=200,
   desc='20 ft carbon sportboat, three crew, fast and twitchy downwind.', crew=3, crewMass=240,
   freeboard=0.60, keel=('bulb', 1.15, 0.38, 0.15), rudder=(0.85, 0.30, -2.55), hike=(0.3, 1.3), color=0x0f0f12, deck=0x2a2d31, phrf=120)
kb(id='melges24', src=('k', 'Melges 24'), name='Melges 24', rig='sloop', hull='planing', kite='asym',
   desc='The original 24 ft sportboat. Five crew hiking hard, 13+ knots on a breezy reach.', crew=5, crewMass=400,
   freeboard=0.70, keel=('bulb', 1.30, 0.42, 0.15), rudder=(1.0, 0.32, -2.95), hike=(0.3, 1.35), color=0xf1f1f1, deck=0x3b4046, phrf=81)

# ---- big boats ----
def bb(**k): k.setdefault('group', 'bigboat'); k.setdefault('hull', 'displacement'); add(**k)
bb(id='j30', src=('j', 'J/30'), name='J/30', rig='sloop', kite='sym', jibKind='genoa', mainA=24.5, genoaA=29.0, kiteA=60.0,
   desc='1979 30 ft racer-cruiser with a fat masthead genoa; still a one-design fleet on Lake Ontario.', crew=6, crewMass=510,
   freeboard=1.05, keel=('fin', 1.15, 1.25, 0.3), rudder=(1.3, 0.45, -3.4), hike=(0.2, 1.4), color=0xf1efe8, deck=0xe0d9c6, phrf=141,
   handicapRef='j35')
bb(id='j33', src=('j', 'J/33'), name='J/33', rig='sloop', kite='sym', jibKind='genoa',
   desc='Rod Johnstone\'s 33 ft masthead racer-cruiser; big genoa, symmetric kite.', crew=7, crewMass=750,
   freeboard=1.05, keel=('fin', 1.40, 1.10, 0.3), rudder=(1.4, 0.45, -3.8), hike=(0.2, 1.45), color=0xf2f0ea, deck=0xddd5c1, phrf=81)
bb(id='j35', aliases=['cruiser'], src=('j', 'J/35'), name='J/35', rig='sloop', kite='sym', jibKind='genoa',
   desc='The 1980s IOR-era J that never stopped winning: 35 ft, masthead, crew of eight.', crew=8, crewMass=617,
   freeboard=1.15, keel=('fin', 1.55, 1.30, 0.3), rudder=(1.5, 0.50, -4.1), hike=(0.2, 1.55), color=0xffffff, deck=0xd9d4c8, phrf=72)
bb(id='j105', src=('j', 'J/105'), name='J/105', rig='sloop', kite='asym',
   desc='The first production boat with a retractable sprit (1991). 35 ft, five crew, huge one-design fleets.', crew=5, crewMass=474,
   freeboard=1.05, keel=('bulb', 1.50, 0.90, 0.3), rudder=(1.5, 0.45, -3.95), hike=(0.2, 1.45), color=0x1e2f4a, deck=0xe1dfd8, phrf=84)
bb(id='j109', src=('j', 'J/109'), name='J/109', rig='sloop', kite='asym',
   desc='35 ft performance cruiser with a sprit; Lake Ontario PHRF staple.', crew=7, crewMass=545,
   freeboard=1.15, keel=('bulb', 1.60, 1.00, 0.3), rudder=(1.55, 0.48, -4.05), hike=(0.2, 1.5), color=0xf2f1ec, deck=0xd6d0c1, phrf=69)
bb(id='j111', src=('j', 'J/111'), name='J/111', rig='sloop', kite='asym',
   desc='36 ft speedster: narrow, light and very quick downwind. Crew of seven.', crew=7, crewMass=640,
   freeboard=1.10, keel=('bulb', 1.75, 0.75, 0.3), rudder=(1.6, 0.45, -4.4), hike=(0.2, 1.45), color=0xb3202a, deck=0xdedbd4, phrf=40)
bb(id='j120', src=('j', 'J/120'), name='J/120', rig='sloop', kite='asym',
   desc='40 ft sprit boat for distance races; comfortable and powerful.', crew=9, crewMass=800,
   freeboard=1.25, keel=('bulb', 1.60, 1.10, 0.35), rudder=(1.7, 0.50, -4.8), hike=(0.2, 1.6), color=0xeceeed, deck=0xd8d2c4, phrf=51)
bb(id='j122', src=('j', 'J/122'), name='J/122', rig='sloop', kite='asym',
   desc='40 ft performance cruiser, the J line\'s offshore racer. Crew of nine.', crew=9, crewMass=766,
   freeboard=1.30, keel=('bulb', 1.70, 1.05, 0.35), rudder=(1.75, 0.50, -4.8), hike=(0.2, 1.6), color=0x2a2f36, deck=0xd9d2c3, phrf=30)
bb(id='cc30', src=('j', 'C&C 30'), name='C&C 30', rig='sloop', kite='asym', hull='planing',
   desc='2014 one-design from the C&C revival: light, 30 ft, enormous kite. Fastest boat here downwind.', crew=8, crewMass=680,
   freeboard=0.95, keel=('bulb', 1.90, 0.60, 0.3), rudder=(1.6, 0.40, -3.9), hike=(0.25, 1.4), color=0xf5f5f5, deck=0x30353b, phrf=27,
   ratingNote='PHRF estimated from ORC GPH 562.5')
bb(id='farr30', src=('j', 'Farr 30'), name='Farr 30', rig='sloop', kite='sym', hull='semi',
   desc='The Mumm 30: 1990s grand-prix one-design, symmetric spinnaker, crew of six.', crew=6, crewMass=525,
   freeboard=0.95, keel=('bulb', 1.65, 0.70, 0.3), rudder=(1.55, 0.42, -3.85), hike=(0.25, 1.4), color=0xe7e9eb, deck=0x2f3439, phrf=45,
   ratingNote='PHRF estimated from ORC GPH 581')

# ---------------------------------------------------------------- build
out = []
old = {}
if os.path.exists(OUT):
    try:
        for b in json.load(open(OUT))['boats']: old[b['id']] = b.get('cal')
    except Exception: pass

for k in B:
    est = []
    typ, key = k['src']
    r = din.get(key) if typ == 'd' else kel.get(key) if typ == 'k' else jbt.get(key)
    r = r or {}
    grp = k['group']
    loa = pick(r.get('loa_m'), None, est, 'loa')
    beam = pick(r.get('beam_m'), None, est, 'beam')
    lwl = k.get('lwl') or r.get('lwl_m')
    if not lwl or (typ == 'd' and lwl >= loa * 0.99): lwl = k.get('lwl') or round(loa * 0.90, 2); est.append('lwl')
    if typ == 'd':
        hullMass = pick(r.get('hull_weight_kg'), None, est, 'hullMass')
        draft = k['board'][1] + 0.12 if k['board'][0] != 'hull' else 0.3
        ballast = 0
        disp = hullMass
    else:
        disp = pick(r.get('displacement_kg'), None, est, 'displacement')
        draft = pick(r.get('draft_m'), None, est, 'draft')
        ballast = pick(r.get('ballast_kg'), k.get('ballast', disp * 0.4), est, 'ballast')
        hullMass = disp
    crewMass = k['crewMass']
    gear = (0.12 * disp if grp == 'dinghy' else 0.05 * disp) if typ == 'd' else (0.03 if grp == 'keelboat' else 0.06) * disp
    sailing = disp + crewMass + gear
    orc = (r.get('orc') or {}) if typ == 'j' else {}
    if orc.get('sailing_displacement_kg'): sailing = orc['sailing_displacement_kg']; gear = sailing - disp - crewMass
    # rig
    I = k.get('I') or r.get('i_m'); J = k.get('J') or r.get('j_m'); P = k.get('P') or r.get('p_m'); E = k.get('E') or r.get('e_m')
    for nm, v in (('I', I), ('J', J), ('P', P), ('E', E)):
        if typ == 'd' and nm in ('P', 'E', 'I', 'J') and k.get(nm) and not r.get(nm.lower() + '_m'): est.append(nm)
    mainA = k.get('mainA') or r.get('main_area_m2')
    if not mainA: mainA = round(0.6 * P * E, 2); est.append('mainArea')
    jibKind = k.get('jibKind', 'jib')
    jibA = None
    if k['rig'] == 'sloop':
        jibA = k.get('genoaA') if jibKind == 'genoa' and k.get('genoaA') else (k.get('jibA') or r.get('largest_headsail_area_m2') or r.get('jib_area_m2') or r.get('genoa_area_m2'))
        if jibA is None: jibA = round(0.5 * I * J * (1.5 if jibKind == 'genoa' else 1.0), 2); est.append('jibArea')
    kiteType = k.get('kite')
    kiteA = None
    if kiteType:
        kiteA = k.get('kiteA') or r.get('spinnaker_area_m2')
        if not kiteA: kiteA = round(1.7 * I * J * 1.0, 1); est.append('kiteArea')
    mast = k.get('mast') or r.get('mast_height_above_water_m')
    if typ != 'd':
        mwl = r.get('mast_height_above_water_m')
        mast = (mwl - k['freeboard']) if mwl else round(max(I, P + 1.0) + 0.15, 2)
        if not mwl: est.append('mastHeight')
    # eye / helm position
    eyeX = -0.32 * loa if grp != 'multihull' else -0.25 * loa
    ent = {
        'id': k['id'], 'aliases': k.get('aliases', []), 'name': k['name'], 'group': grp, 'desc': k['desc'],
        'hull': {'type': k['hull'], 'loa': loa, 'lwl': lwl, 'beam': beam, 'freeboard': k['freeboard'], 'cp': k.get('cp', 0.54 if typ != 'd' else 0.56),
                 'hulls': 2 if k['hull'] == 'cat' else 1, 'hullSep': k.get('hullSep', 0), 'hullBeam': k.get('hullBeam', 0),
                 'boatMass': round(hullMass, 1), 'ballast': round(ballast, 1), 'gear': round(gear, 1), 'sailingMass': round(sailing, 1), 'draft': round(draft, 3)},
        'crew': {'n': k['crew'], 'mass': crewMass, 'trapeze': k.get('trapeze', 0), 'hikeMin': k['hike'][0], 'hikeMax': k['hike'][1]},
        'rig': {'type': k['rig'], 'I': I, 'J': J, 'P': P, 'E': E, 'mast': round(mast, 2), 'main': mainA,
                'jib': jibA, 'jibKind': jibKind if jibA else None, 'kite': kiteA, 'kiteType': kiteType,
                'bowsprit': k.get('bowsprit', round(0.2 * J, 2) if kiteType == 'asym' and J else 0)},
        'foils': {},
        'rating': {'phrf': k.get('phrf'), 'dpn': k.get('dpn'), 'gph': r.get('orc_gph') or orc.get('gph_s_per_nm'), 'note': k.get('ratingNote')},
        'render': {'color': k['color'], 'deck': k['deck'], 'sail': k.get('sailColor', 0xf4f2ec), 'eyeX': round(eyeX, 2)},
        'estimated': est,
        'sources': r.get('sources', [])[:4],
    }
    if k['id'] in PLANE_DRAG: ent['hull']['planeDrag'] = PLANE_DRAG[k['id']]
    if typ == 'd':
        bt, span, chord, x = k['board']
        ent['foils']['keel'] = {'type': bt, 'span': span, 'chord': chord, 'x': x}
    else:
        kt, span, chord, x = k['keel']
        ent['foils']['keel'] = {'type': kt, 'span': span, 'chord': chord, 'x': x}
    rs, rc, rx = k['rudder']
    ent['foils']['rudder'] = {'span': rs, 'chord': rc, 'x': rx * (loa / 4.23 if typ == 'd' and abs(rx) < 3 and False else 1), 'count': 2 if k['hull'] == 'cat' else 1}
    # targets
    if k.get('targets'): ent['targets'] = k['targets']
    elif typ == 'k' and r.get('polar'): ent['targets'] = orc_targets_k(r['polar'])
    elif typ == 'j' and r.get('polar'): ent['targets'] = orc_targets_j(r['polar'])
    if ent.get('targets') and None in ent['targets']['beat_vmg']:  # Tartan 10: partial polar
        ent['targets']['partial'] = True
    if not ent.get('targets'):
        if grp in ('dinghy', 'multihull'): ent['handicap'] = {'by': 'dpn', 'ref': 'ilca7'}
        else: ent['handicap'] = {'by': 'phrf', 'ref': k.get('handicapRef', 'j22')}
    ent['cal'] = old.get(k['id']) or {'rrLow': 1.0, 'rrHigh': 1.0, 'sail': 1.0, 'kite': 1.0}
    out.append(ent)

json.dump({'version': 2, 'note': 'Boat classes for Lake Effect Regatta. Units SI (m, kg, m2); target speeds in knots. '
           '"estimated" lists fields filled by estimate where published data was missing. cal = VPP calibration factors written by tools/vpp.',
           'boats': out}, open(OUT, 'w'), indent=1)
print('wrote', OUT, len(out), 'boats')
for e in out: print('%-10s %-6s loa %.2f lwl %.2f disp %7.0f sail %7.0f main %5.1f jib %s kite %s est=%s' % (e['id'], e['group'][:6], e['hull']['loa'], e['hull']['lwl'], e['hull']['boatMass'], e['hull']['sailingMass'], e['rig']['main'], e['rig']['jib'], e['rig']['kite'], ','.join(e['estimated'])))
