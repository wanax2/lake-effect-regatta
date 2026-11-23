#!/usr/bin/env python3
"""Writes data/climate.json: monthly sailing-hours climatology per region.
Values are afternoon (racing-hours) means distilled from the sources listed in "sources" below
(NDBC buoy summaries, GLERL long-term surface temperatures, NWS normals, published race climatologies).
Sectors: N NE E SE S SW W NW, percent of afternoons. spd: mean afternoon wind (kn). gust: gust factor.
water/air: surface water temp and afternoon air high (deg C). fog/storm/gale: probability per day
(fog = visibility < 1 km at some point in racing hours; storm = thunderstorm; gale = >= 25 kn). fronts: cold fronts per week.
swell: [Hs m, Tp s, from deg] (ocean only)."""
import json, os

def M(*rows): return [list(r) for r in rows]

R = []
# Lake Ontario: NDBC 45012 / 45135 / Grimsby buoy (annual mean W 276 deg, 9 kn; summer SW).
R.append(dict(id="ontario", name="Lake Ontario", lakes=["Lake Ontario", "Niagara River", "Toronto Harbour", "Hamilton Harbour", "Sodus Bay", "Henderson Bay"], bbox=[43.15, 44.30, -79.95, -75.9],
  spd=[17, 16, 15, 13, 11, 10, 9.5, 9.5, 11, 13, 15, 16], gust=[1.45, 1.45, 1.4, 1.35, 1.25, 1.25, 1.25, 1.25, 1.3, 1.4, 1.45, 1.45],
  dirs=M((6,5,5,5,10,25,25,19),(6,6,6,5,10,24,24,19),(8,8,7,6,10,22,22,17),(8,10,10,8,12,20,18,14),(8,10,10,10,14,22,14,12),(7,8,8,10,15,28,14,10),
         (6,7,6,9,16,32,14,10),(7,8,8,10,16,28,13,10),(8,9,9,9,14,24,15,12),(8,8,7,7,12,24,19,15),(7,6,6,6,10,24,23,18),(6,5,5,5,10,25,25,19)),
  water=[2, 1.5, 2, 4, 8, 14, 20, 22, 19, 14, 9, 5], air=[-1, 0, 5, 13, 20, 25, 28, 27, 23, 16, 9, 2],
  fog=[.03, .03, .05, .10, .12, .12, .06, .04, .04, .04, .04, .03], storm=[0, 0, .02, .05, .10, .18, .22, .18, .10, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.15, .13, .10, .05, .02, .01, .01, .01, .04, .08, .15, .15]))
# Lake Erie: NDBC 45005 / 45142 / 45132; long SW-NE axis channels SW gales; shallow and warm.
R.append(dict(id="erie", name="Lake Erie", lakes=["Lake Erie", "Presque Isle Bay"], bbox=[41.35, 42.95, -83.5, -78.85],
  spd=[18, 17, 15, 13, 11, 10, 9.5, 9.5, 11, 14, 16, 17], gust=[1.45, 1.45, 1.4, 1.35, 1.25, 1.25, 1.25, 1.25, 1.3, 1.4, 1.45, 1.45],
  dirs=M((5,4,5,6,12,30,22,16),(6,5,6,6,12,28,21,16),(8,8,8,7,12,24,19,14),(8,10,10,9,13,22,16,12),(8,10,10,10,15,24,13,10),(7,8,8,10,16,30,12,9),
         (6,7,7,9,17,33,12,9),(7,8,8,10,17,29,12,9),(8,9,9,9,15,26,13,11),(7,8,8,8,13,27,16,13),(6,6,6,6,12,28,20,16),(5,5,5,6,12,30,21,16)),
  water=[1, .5, 1.5, 5, 12, 19, 23.5, 24, 21, 15, 9, 4], air=[0, 1, 6, 13, 20, 25, 28, 27, 23, 16, 9, 3],
  fog=[.03, .03, .05, .08, .09, .08, .05, .04, .04, .04, .04, .03], storm=[0, 0, .03, .06, .12, .20, .23, .19, .11, .04, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.16, .14, .10, .05, .02, .01, .01, .01, .04, .09, .16, .16]))
# Lake Michigan: NDBC 45007 / 45002 (lakeeriewx Chicago-Mac climatology: July mostly S-SW, ~8 kn mean, 10 kn gusts; 45002 S-WSW 46%).
R.append(dict(id="michigan", name="Lake Michigan", lakes=["Lake Michigan", "Grand Traverse Bay", "Green Bay"], bbox=[41.6, 46.1, -88.1, -84.7],
  spd=[18, 17, 15, 13, 10, 8.5, 8, 8.5, 11, 14, 16, 17], gust=[1.4, 1.4, 1.35, 1.3, 1.25, 1.25, 1.25, 1.25, 1.3, 1.35, 1.4, 1.4],
  dirs=M((10,4,4,6,14,22,22,18),(10,5,5,6,14,21,21,18),(11,8,7,8,15,19,17,15),(11,10,9,10,16,18,13,13),(11,10,9,11,19,19,11,10),(9,7,7,12,22,23,11,9),
         (8,6,6,11,24,25,12,8),(9,7,7,12,22,23,12,8),(10,8,7,10,19,21,14,11),(10,7,6,9,17,21,16,14),(10,5,5,7,15,22,20,16),(10,4,4,6,14,22,22,18)),
  water=[3, 2, 3, 5, 8, 13, 19, 21, 18, 13, 8, 5], air=[-1, 1, 7, 14, 20, 26, 28, 27, 24, 17, 9, 2],
  fog=[.03, .04, .06, .11, .14, .13, .07, .04, .04, .04, .04, .03], storm=[0, 0, .03, .06, .10, .16, .18, .15, .09, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.15, .13, .10, .05, .02, .01, .01, .01, .04, .09, .16, .15]))
# Lake Huron: NDBC 45008 / 45003; colder than Michigan (GLERL), Saginaw Bay warm.
R.append(dict(id="huron", name="Lake Huron", lakes=["Lake Huron", "Georgian Bay", "Saginaw Bay", "St. Clair River", "Lake St. Clair"], bbox=[42.9, 46.4, -84.9, -79.6],
  spd=[18, 17, 15, 13, 10.5, 9, 8.5, 9, 11, 14, 16, 17], gust=[1.4, 1.4, 1.35, 1.3, 1.25, 1.25, 1.25, 1.25, 1.3, 1.35, 1.4, 1.4],
  dirs=M((9,5,5,5,11,23,24,18),(9,6,6,6,11,22,23,17),(10,9,8,7,12,20,19,15),(11,11,10,9,13,18,15,13),(11,11,10,10,15,19,13,11),(9,8,8,10,18,24,13,10),
         (8,7,7,9,19,27,13,10),(9,8,8,10,18,25,13,9),(10,9,8,9,15,22,15,12),(10,8,7,8,13,22,17,15),(9,6,6,6,12,23,21,17),(9,5,5,5,11,23,24,18)),
  water=[2, 1, 1, 3, 6, 11, 17, 20, 17, 12, 7, 4], air=[-2, -1, 4, 12, 19, 24, 27, 26, 22, 15, 7, 1],
  fog=[.03, .03, .06, .12, .16, .15, .08, .05, .04, .04, .04, .03], storm=[0, 0, .02, .05, .09, .15, .17, .14, .08, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.16, .14, .10, .05, .02, .01, .01, .01, .05, .10, .17, .16]))
# Finger Lakes: deep glacial troughs channel the wind up and down the lake (S on summer afternoons, NW behind fronts).
fl_dirs = M((24,4,3,5,26,12,10,16),(24,4,3,5,26,12,10,16),(22,5,4,6,27,12,9,15),(20,5,4,7,30,13,8,13),(18,5,3,7,33,15,8,11),(16,4,3,7,35,16,8,11),
            (15,4,3,7,37,16,8,10),(16,4,3,7,35,16,8,11),(18,4,3,6,32,15,9,13),(21,4,3,5,29,14,10,14),(23,4,3,5,27,12,10,16),(24,4,3,5,26,12,10,16))
R.append(dict(id="fingerlakes", name="Finger Lakes", lakes=["Cayuga Lake", "Seneca Lake", "Keuka Lake", "Canandaigua Lake", "Skaneateles Lake", "Owasco Lake"], bbox=[42.3, 43.0, -77.5, -76.2],
  spd=[13, 13, 12, 11, 9.5, 8.5, 8, 8, 9, 10.5, 12, 13], gust=[1.5, 1.5, 1.5, 1.45, 1.4, 1.4, 1.4, 1.4, 1.4, 1.45, 1.5, 1.5], dirs=fl_dirs,
  water=[3, 2, 3, 6, 11, 17, 22, 23, 20, 14, 9, 5], air=[0, 1, 6, 14, 21, 25, 28, 27, 23, 16, 9, 2],
  fog=[.03, .03, .04, .05, .06, .06, .05, .06, .08, .08, .06, .04], storm=[0, 0, .02, .05, .11, .18, .22, .18, .10, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.06, .05, .05, .03, .01, .01, .01, .01, .02, .03, .05, .06]))
R.append(dict(id="oneida", name="Oneida Lake", lakes=["Oneida Lake"], bbox=[43.1, 43.3, -76.2, -75.7],
  spd=[15, 14, 13, 12, 10, 9, 8.5, 8.5, 10, 12, 14, 15], gust=[1.45]*12,
  dirs=M(*[(8,5,6,6,11,20,28,16)]*12), water=[1, 1, 2, 7, 14, 20, 24, 24, 20, 13, 7, 3], air=[-2, -1, 4, 13, 20, 25, 28, 27, 22, 15, 8, 1],
  fog=[.03, .03, .04, .05, .06, .05, .05, .06, .08, .07, .05, .03], storm=[0, 0, .02, .05, .10, .17, .20, .17, .10, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.08, .07, .06, .03, .01, .01, .01, .01, .02, .05, .08, .08]))
R.append(dict(id="chautauqua", name="Chautauqua Lake", lakes=["Chautauqua Lake"], bbox=[42.0, 42.3, -79.6, -79.2],
  spd=[13, 13, 12, 11, 9, 8, 7.5, 7.5, 8.5, 10, 12, 13], gust=[1.45]*12,
  dirs=M(*[(8,5,5,7,14,27,20,14)]*12), water=[2, 1, 2, 6, 13, 20, 24, 24, 20, 14, 8, 3], air=[-2, -1, 4, 12, 19, 24, 26, 25, 21, 15, 8, 1],
  fog=[.03, .03, .04, .05, .06, .05, .05, .06, .08, .07, .05, .03], storm=[0, 0, .02, .05, .11, .18, .21, .17, .10, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.06, .05, .05, .03, .01, .01, .01, .01, .02, .04, .06, .06]))
# Lake Champlain: forced channeling along the N-S valley; southerly low-level jets 5-10x a year, mostly late summer to early winter (Lake Champlain Committee).
R.append(dict(id="champlain", name="Lake Champlain", lakes=["Lake Champlain"], bbox=[43.55, 45.1, -73.5, -73.0],
  spd=[14, 14, 13, 12, 10.5, 9.5, 9, 9, 10.5, 12, 14, 14], gust=[1.4]*12,
  dirs=M((28,3,2,3,36,8,7,13),(28,3,2,3,36,8,7,13),(27,4,2,4,37,8,6,12),(26,4,2,4,39,8,6,11),(24,4,2,4,42,9,5,10),(22,3,2,4,45,9,5,10),
         (21,3,2,4,47,9,5,9),(22,3,2,4,45,9,5,10),(24,3,2,4,42,9,6,10),(26,3,2,3,40,8,6,12),(28,3,2,3,37,8,6,13),(28,3,2,3,36,8,7,13)),
  water=[1, .5, 1, 4, 10, 17, 22, 23, 19, 13, 8, 4], air=[-4, -3, 3, 12, 19, 24, 27, 26, 21, 14, 6, -1],
  fog=[.03, .03, .04, .05, .05, .05, .05, .07, .09, .08, .05, .03], storm=[0, 0, .02, .04, .09, .15, .18, .15, .08, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.06, .05, .05, .04, .02, .01, .01, .02, .04, .06, .07, .06]))
R.append(dict(id="lakegeorge", name="Lake George", lakes=["Lake George"], bbox=[43.4, 43.9, -73.8, -73.35],
  spd=[11, 11, 10, 9.5, 8.5, 7.5, 7, 7, 8, 9, 10.5, 11], gust=[1.5]*12,
  dirs=M(*[(30,3,2,3,38,8,5,11)]*12), water=[1, .5, 1, 4, 10, 17, 22, 23, 19, 13, 7, 3], air=[-4, -2, 3, 13, 20, 24, 27, 26, 21, 14, 6, -1],
  fog=[.03, .03, .04, .05, .05, .05, .05, .07, .09, .08, .05, .03], storm=[0, 0, .02, .04, .09, .15, .18, .15, .08, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.03]*12))
R.append(dict(id="simcoe", name="Lake Simcoe", lakes=["Lake Simcoe"], bbox=[44.1, 44.65, -79.7, -79.1],
  spd=[15, 14, 13, 12, 10.5, 9.5, 9, 9, 10.5, 12, 14, 15], gust=[1.4]*12,
  dirs=M(*[(8,6,6,7,13,22,22,16)]*12), water=[1, .5, 1, 4, 11, 18, 22, 23, 19, 13, 7, 3], air=[-5, -4, 2, 11, 19, 24, 27, 25, 21, 13, 5, -2],
  fog=[.03, .03, .04, .06, .07, .06, .05, .06, .08, .07, .05, .03], storm=[0, 0, .02, .04, .09, .15, .18, .15, .08, .03, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.08, .07, .06, .04, .02, .01, .01, .01, .03, .06, .09, .08]))
# Ocean. New England coast: Newport's SW sea breeze ~215-255 deg (North Sails / Marshall); Block Island Sound fog in early summer.
R.append(dict(id="newengland", name="Rhode Island & Block Island Sound", ocean=True, lakes=["Narragansett Bay", "Block Island Sound", "Buzzards Bay", "Long Island Sound", "Rhode Island Sound"], bbox=[40.3, 42.4, -74.0, -69.5],
  spd=[17, 17, 16, 14, 12.5, 12, 12, 11.5, 12.5, 14, 16, 17], gust=[1.35, 1.35, 1.3, 1.3, 1.25, 1.2, 1.2, 1.2, 1.25, 1.3, 1.35, 1.35],
  dirs=M((14,9,4,5,9,19,20,20),(14,10,5,5,9,18,19,20),(13,11,6,6,10,19,17,18),(10,10,7,8,13,24,14,14),(7,8,6,9,16,33,12,9),(5,6,5,8,17,41,10,8),
         (4,5,4,8,17,45,10,7),(5,6,5,9,17,41,10,7),(8,10,7,9,14,30,12,10),(11,11,6,7,11,24,15,15),(13,10,5,6,10,20,18,18),(14,9,4,5,9,19,20,20)),
  water=[5, 4, 4, 7, 11, 16, 20, 21, 19, 15, 11, 7], air=[3, 4, 8, 13, 19, 24, 27, 26, 23, 17, 11, 6],
  fog=[.05, .06, .08, .12, .20, .22, .18, .12, .08, .06, .05, .05], storm=[0, 0, .01, .02, .04, .06, .08, .07, .04, .02, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.20, .18, .14, .08, .03, .02, .02, .02, .05, .10, .16, .20],
  swell=M((1.6,8,120),(1.6,8,120),(1.4,8,130),(1.2,8,150),(1.0,8,170),(0.9,8,180),(0.9,8,180),(1.0,9,170),(1.3,10,150),(1.4,9,130),(1.5,8,120),(1.6,8,120))))
R.append(dict(id="chesapeake", name="Chesapeake Bay", lakes=["Chesapeake Bay", "Severn River"], bbox=[36.8, 39.6, -77.5, -75.95],
  spd=[13, 13, 13, 12, 10, 8.5, 8, 8, 9.5, 11, 12, 13], gust=[1.4, 1.4, 1.4, 1.35, 1.35, 1.35, 1.4, 1.4, 1.35, 1.35, 1.4, 1.4],
  dirs=M((16,7,4,5,10,16,18,24),(15,8,5,6,10,16,17,23),(14,9,6,7,12,18,15,19),(15,12,7,8,13,18,12,15),(11,9,7,10,20,23,10,10),(8,7,7,12,25,25,8,8),
         (7,6,6,11,26,28,8,8),(8,8,8,12,24,24,8,8),(13,12,9,10,17,18,10,11),(15,11,6,7,12,17,14,18),(16,8,4,5,10,17,17,23),(16,7,4,5,10,16,18,24)),
  water=[5, 5, 8, 13, 18, 24, 27, 27, 24, 18, 12, 7], air=[7, 9, 14, 20, 25, 30, 32, 31, 27, 21, 15, 9],
  fog=[.05, .05, .05, .06, .05, .03, .02, .02, .03, .04, .05, .05], storm=[0, 0, .02, .06, .15, .22, .26, .22, .12, .04, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.10, .10, .08, .05, .02, .01, .01, .01, .03, .05, .08, .10]))
R.append(dict(id="midatlantic", name="Mid-Atlantic coast", ocean=True, lakes=["Atlantic Ocean"], bbox=[36.5, 40.3, -75.95, -72.0],
  spd=[18, 18, 17, 15, 13, 12, 11.5, 11.5, 13, 15, 17, 18], gust=[1.3]*12,
  dirs=M((15,10,5,5,9,18,19,19),(15,11,5,5,9,17,19,19),(14,12,6,6,11,18,17,16),(11,12,8,9,14,22,13,11),(7,9,8,11,18,29,10,8),(5,7,7,11,20,34,9,7),
         (5,6,6,10,21,37,9,6),(6,8,8,11,20,32,9,6),(10,14,9,10,15,22,10,10),(13,13,7,7,12,19,14,15),(15,11,5,6,10,18,17,18),(15,10,5,5,9,18,19,19)),
  water=[8, 7, 7, 10, 14, 19, 23, 24, 22, 18, 14, 10], air=[5, 6, 10, 15, 20, 25, 28, 27, 24, 18, 12, 7],
  fog=[.05, .05, .06, .08, .10, .08, .05, .03, .03, .04, .04, .05], storm=[0, 0, .01, .03, .05, .08, .10, .09, .05, .02, .01, 0],
  fronts=[2, 2, 2, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.1], gale=[.22, .20, .16, .09, .04, .02, .02, .02, .06, .11, .18, .22],
  swell=M((1.8,8,90),(1.8,8,90),(1.6,8,100),(1.4,8,120),(1.1,8,150),(1.0,8,160),(1.0,8,160),(1.1,9,150),(1.5,10,110),(1.6,9,90),(1.7,8,90),(1.8,8,90))))
# Western North Atlantic / Gulf Stream / Bermuda: summer flow round the Bermuda High; Bermuda June mostly S, ~10 kn, water 23-26 C (WeatherSpark).
R.append(dict(id="atlantic", name="Western North Atlantic", ocean=True, lakes=["North Atlantic", "Sargasso Sea", "Bermuda"], bbox=[30.0, 40.3, -72.0, -58.0],
  spd=[20, 20, 18, 16, 14, 13, 12, 12, 14, 16, 18, 20], gust=[1.25]*12,
  dirs=M((12,10,6,6,9,17,20,20),(12,10,6,6,9,17,20,20),(11,11,7,7,11,19,18,16),(9,10,9,10,15,22,14,11),(6,8,9,12,19,27,11,8),(5,6,8,13,22,30,9,7),
         (4,5,8,14,24,31,8,6),(5,6,9,14,23,29,8,6),(8,10,11,12,18,22,10,9),(10,11,9,9,14,20,14,13),(12,10,7,7,11,18,18,17),(12,10,6,6,9,17,20,20)),
  water=[19, 18, 18, 19, 21, 24, 26, 27, 26, 24, 22, 20], air=[19, 18, 19, 20, 23, 26, 28, 29, 28, 25, 22, 20],
  fog=[.02, .02, .03, .04, .05, .04, .02, .01, .01, .01, .02, .02], storm=[.02, .02, .03, .04, .06, .08, .09, .10, .09, .05, .03, .02],
  fronts=[2, 2, 1.8, 1.5, 1.2, 0.9, 0.6, 0.6, 0.9, 1.3, 1.7, 2], gale=[.25, .22, .18, .10, .05, .03, .02, .03, .07, .12, .18, .24],
  swell=M((2.2,9,60),(2.2,9,60),(2.0,9,70),(1.7,9,90),(1.4,9,110),(1.3,9,120),(1.3,9,130),(1.4,10,130),(1.8,11,90),(1.9,10,70),(2.0,9,60),(2.2,9,60))))

# ---------------- World harbours ----------------
# Afternoon racing-hours climatology for the world ports in data/world/index.json. Monthly rows run Jan..Dec, so in the southern
# hemisphere January is mid-summer. dirs: seasonal blend between a winter and a summer sector table (local season); speeds,
# temperatures and probabilities are explicit monthly lists. Values distilled from the national met-service normals, buoy /
# windsurf-spot statistics and sailing local-knowledge sources listed under "sources".
import math
def seas(winter, summer, south=False, peak=6):
    """12 monthly sector rows blending a winter and a summer table; summer peaks in July (north) or January (south)."""
    rows = []
    for m in range(12):
        w = 0.5 - 0.5 * math.cos(2 * math.pi * (m - peak + 6) / 12) if not south else 0.5 + 0.5 * math.cos(2 * math.pi * m / 12)
        r = [a * (1 - w) + b * w for a, b in zip(winter, summer)]
        t = sum(r); rows.append([round(x * 100 / t, 1) for x in r])
    return rows
def sw(winter, summer, south=False):
    """monthly swell [Hs, Tp, from] blended winter->summer."""
    out = []
    for m in range(12):
        w = 0.5 - 0.5 * math.cos(2 * math.pi * m / 12) if not south else 0.5 + 0.5 * math.cos(2 * math.pi * m / 12)
        hs = winter[0] * (1 - w) + summer[0] * w; tp = winter[1] * (1 - w) + summer[1] * w
        d = (winter[2] + ((summer[2] - winter[2] + 180) % 360 - 180) * w) % 360
        out.append([round(hs, 2), round(tp, 1), round(d)])
    return out
def W(id, name, lakes, lat, lon, spd, gust, dirs, water, air, fog, storm, fronts, gale, swell=None, ocean=False, r=1.2):
    d = dict(id=id, name=name, lakes=lakes, bbox=[lat - r, lat + r, lon - r, lon + r], spd=spd, gust=gust if isinstance(gust, list) else [gust] * 12,
             dirs=dirs, water=water, air=air, fog=fog, storm=storm, fronts=fronts, gale=gale, world=True)
    if ocean: d["ocean"] = True
    if swell: d["swell"] = swell
    R.append(d)
NF = [2.2, 2.1, 2.0, 1.7, 1.4, 1.2, 1.1, 1.2, 1.5, 1.9, 2.1, 2.2]   # mid-latitude northern fronts/week
# Northern Europe ---------------------------------------------------------------------------------------------------------
# The Solent: prevailing SW; summer sea breeze veers it towards S-SW and fills in by early afternoon (Cowes Week reports).
W("solent", "The Solent", ["The Solent", "Cowes"], 50.77, -1.30,
  [15, 15, 14, 12, 11, 10, 10, 10, 11, 13, 14, 15], 1.35, seas((8, 6, 6, 6, 12, 26, 22, 14), (6, 6, 5, 8, 18, 32, 15, 10)),
  [9, 8, 8, 9, 12, 15, 17, 18, 17, 15, 12, 10], [8, 8, 10, 13, 17, 19, 22, 22, 19, 15, 11, 9],
  [.05, .05, .05, .05, .05, .04, .03, .03, .04, .05, .06, .06], [.01, .01, .01, .02, .03, .04, .05, .05, .03, .02, .01, .01], NF,
  [.18, .16, .12, .07, .04, .02, .02, .03, .05, .10, .15, .18], r=0.6)
# Kiel Fjord: W-SW dominant, easterlies in spring; Kiel Week (late June) famously changeable (yacht.de).
W("kiel", "Kiel Fjord / Western Baltic", ["Baltic Sea", "Kieler Foerde", "Kiel"], 54.36, 10.15,
  [14, 14, 13, 11, 10, 9.5, 9.5, 9.5, 10.5, 12, 13, 14], 1.35, seas((6, 6, 9, 10, 12, 22, 23, 12), (8, 9, 10, 8, 9, 19, 24, 13)),
  [3, 2, 3, 6, 10, 15, 18, 18, 16, 12, 8, 5], [3, 4, 7, 12, 16, 19, 22, 22, 18, 13, 8, 4],
  [.08, .07, .07, .07, .06, .04, .03, .03, .04, .06, .08, .09], [0, 0, .01, .02, .04, .06, .08, .07, .04, .01, 0, 0], NF,
  [.15, .13, .10, .05, .03, .02, .02, .03, .05, .10, .13, .15], r=0.8)
W("oresund", "Oresund", ["Oresund", "Copenhagen"], 55.69, 12.60,
  [15, 14, 13, 11, 10, 9.5, 9.5, 9.5, 11, 12.5, 14, 15], 1.35, seas((6, 6, 10, 11, 10, 20, 24, 13), (9, 7, 9, 8, 9, 19, 25, 14)),
  [3, 2, 3, 6, 10, 15, 18, 18, 15, 12, 8, 5], [3, 3, 6, 11, 16, 19, 22, 22, 18, 13, 8, 4],
  [.08, .07, .07, .06, .05, .04, .03, .03, .04, .06, .08, .09], [0, 0, .01, .02, .04, .06, .08, .07, .04, .01, 0, 0], NF,
  [.16, .14, .11, .06, .03, .02, .02, .03, .06, .11, .14, .16], r=0.8)
W("galway", "Galway Bay", ["Galway Bay"], 53.26, -9.05,
  [19, 18, 17, 14, 13, 12, 12, 12, 14, 16, 17, 18], 1.4, seas((6, 4, 6, 10, 14, 26, 22, 12), (8, 4, 4, 6, 10, 24, 26, 18)),
  [10, 9, 9, 10, 12, 14, 16, 16, 15, 13, 12, 11], [8, 9, 10, 12, 15, 17, 19, 19, 17, 14, 10, 8],
  [.04, .04, .04, .05, .05, .05, .06, .06, .05, .04, .04, .04], [.02, .02, .01, .01, .01, .02, .02, .02, .02, .02, .02, .02],
  [2.5, 2.4, 2.2, 1.8, 1.5, 1.3, 1.3, 1.4, 1.7, 2.1, 2.4, 2.5], [.30, .27, .22, .12, .07, .05, .05, .06, .10, .18, .25, .30],
  swell=sw((3.0, 12, 260), (1.5, 9, 250)), ocean=True, r=0.6)
# Atlantic Iberia: the summer nortada (N-NW, 15-25 kn on summer afternoons, strongest at Guincho/Cascais).
W("lisbon", "Lisbon & Cascais", ["Tagus", "Lisbon", "Cascais"], 38.69, -9.22,
  [12, 12, 13, 13, 14, 15, 17, 16, 13, 11, 11, 12], 1.35, seas((14, 8, 6, 10, 14, 18, 14, 16), (40, 6, 2, 2, 3, 6, 11, 30)),
  [15, 14, 14, 15, 16, 17, 18, 19, 19, 18, 16, 15], [15, 16, 19, 20, 22, 26, 28, 29, 27, 23, 18, 15],
  [.04, .04, .03, .04, .05, .06, .06, .07, .06, .05, .04, .04], [.02, .02, .02, .02, .02, .01, .01, .01, .02, .03, .02, .02],
  [1.8, 1.7, 1.5, 1.3, 1.0, 0.5, 0.2, 0.2, 0.6, 1.2, 1.6, 1.8], [.10, .09, .07, .04, .03, .03, .03, .03, .03, .06, .09, .10],
  swell=sw((2.5, 12, 300), (1.5, 9, 330)), ocean=True, r=0.6)
# Mediterranean ----------------------------------------------------------------------------------------------------------
# Marseille: the Mistral (NW, often 25-40 kn, on roughly a third of days, most in winter and spring); summer SW sea breeze.
W("marseille", "Gulf of Lion / Marseille", ["Marseille"], 43.295, 5.36,
  [14, 14, 14, 13, 12, 12, 12, 11, 11, 12, 13, 14], 1.5, seas((8, 5, 8, 10, 6, 6, 10, 47), (6, 4, 6, 12, 10, 16, 14, 32)),
  [13, 13, 13, 14, 17, 21, 23, 23, 21, 19, 16, 14], [12, 13, 16, 19, 23, 27, 30, 30, 26, 21, 16, 13],
  [.02, .02, .02, .02, .02, .01, .01, .01, .02, .02, .02, .02], [.01, .01, .01, .02, .04, .05, .04, .05, .06, .05, .03, .02],
  [1.4, 1.4, 1.3, 1.2, 1.0, 0.7, 0.5, 0.5, 0.8, 1.1, 1.3, 1.4], [.15, .14, .14, .10, .08, .06, .05, .05, .06, .09, .12, .15], r=0.5)
# Palma: the summer 'embat' sea breeze (SW, 12-16 kn from early afternoon); winter northerlies.
W("palma", "Bay of Palma", ["Palma", "Mallorca"], 39.565, 2.63,
  [10, 10, 10, 10, 10, 11, 11, 10.5, 10, 9.5, 10, 10], 1.35, seas((24, 14, 8, 8, 8, 12, 10, 16), (4, 4, 6, 14, 24, 34, 8, 6)),
  [14, 14, 14, 16, 18, 22, 25, 26, 24, 21, 18, 15], [15, 15, 17, 19, 23, 27, 30, 30, 27, 23, 19, 16],
  [.02, .02, .02, .02, .02, .02, .01, .01, .02, .02, .02, .02], [.02, .02, .02, .03, .03, .03, .02, .04, .07, .06, .04, .02],
  [1.2, 1.2, 1.1, 1.0, 0.8, 0.4, 0.2, 0.3, 0.6, 0.9, 1.1, 1.2], [.08, .08, .07, .04, .02, .01, .01, .01, .03, .05, .07, .08], r=0.5)
# Malta: NW 'majjistral' most of the year; the Gregale (NE) brings winter storms and big seas into Grand Harbour.
W("malta", "Malta", ["Valletta", "Malta"], 35.90, 14.51,
  [14, 14, 13, 12, 11, 11, 11, 10, 10, 11, 13, 14], 1.35, seas((10, 16, 6, 8, 8, 8, 14, 30), (8, 8, 4, 6, 6, 8, 16, 44)),
  [15, 15, 15, 16, 19, 22, 25, 26, 25, 22, 19, 16], [16, 16, 17, 20, 24, 28, 31, 31, 28, 25, 21, 17],
  [.02, .02, .03, .03, .02, .01, .01, .01, .01, .02, .02, .02], [.04, .03, .03, .02, .02, .02, .01, .02, .05, .06, .05, .04],
  [1.4, 1.3, 1.2, 1.0, 0.7, 0.4, 0.2, 0.3, 0.6, 1.0, 1.2, 1.4], [.12, .10, .09, .05, .03, .02, .01, .01, .03, .06, .09, .12],
  swell=sw((1.6, 8, 330), (0.8, 6, 310)), ocean=True, r=0.5)
# South Atlantic -------------------------------------------------------------------------------------------------------
# Cape Town: the summer south-easter 'Cape Doctor' (often 20-35 kn); winter NW frontal gales; cold Benguela water.
W("capetown", "Table Bay", ["Table Bay", "Cape Town"], -33.905, 18.43,
  [19, 18, 16, 13, 12, 12, 12, 12, 13, 15, 17, 19], 1.4, seas((14, 4, 4, 14, 12, 12, 16, 24), (4, 2, 4, 40, 24, 6, 6, 14), south=True),
  [15, 14, 14, 14, 14, 13, 13, 13, 13, 13, 14, 14], [26, 27, 25, 23, 20, 18, 18, 18, 19, 21, 24, 25],
  [.04, .05, .06, .07, .06, .05, .04, .04, .04, .04, .04, .04], [.01, .01, .01, .02, .02, .02, .02, .02, .02, .01, .01, .01],
  [0.6, 0.6, 0.9, 1.3, 1.6, 1.8, 1.8, 1.7, 1.4, 1.0, 0.7, 0.6], [.18, .15, .10, .08, .10, .12, .12, .10, .08, .10, .14, .18],
  swell=sw((3.5, 13, 230), (2.0, 11, 220), south=True), ocean=True, r=0.6)
# Rio: afternoon SE-S sea breeze into Guanabara Bay; summer storms; winter cold fronts bring SW.
W("rio", "Guanabara Bay", ["Guanabara", "Rio de Janeiro"], -22.94, -43.165,
  [10, 10, 9.5, 9, 8.5, 8, 8.5, 9, 10, 10.5, 10.5, 10], 1.35, seas((6, 6, 8, 24, 26, 18, 6, 6), (6, 8, 12, 32, 26, 8, 4, 4), south=True),
  [25, 26, 25, 24, 23, 22, 21, 21, 21, 22, 23, 24], [30, 31, 30, 28, 26, 25, 25, 26, 25, 26, 28, 29],
  [.02, .02, .02, .03, .04, .04, .04, .04, .03, .02, .02, .02], [.18, .15, .12, .06, .03, .02, .02, .02, .04, .07, .10, .15],
  [0.5, 0.5, 0.6, 0.8, 1.0, 1.1, 1.1, 1.0, 0.9, 0.8, 0.7, 0.6], [.02, .02, .02, .03, .04, .04, .04, .04, .03, .03, .02, .02],
  swell=sw((1.8, 11, 180), (1.2, 9, 160), south=True), ocean=True, r=0.5)
# Rio de la Plata: summer E-NE sea breeze; the pampero (SW squall after cold fronts) and the sudestada (SE gales, floods).
W("plata", "Rio de la Plata", ["Rio de la Plata", "Buenos Aires"], -34.56, -58.39,
  [11, 11, 10, 10, 10, 10, 11, 11, 12, 12, 12, 11], 1.45, seas((14, 10, 8, 10, 12, 20, 14, 12), (12, 18, 22, 16, 8, 8, 6, 10), south=True),
  [24, 24, 22, 19, 15, 12, 11, 11, 13, 16, 20, 23], [30, 29, 27, 23, 19, 16, 15, 17, 19, 22, 26, 29],
  [.02, .02, .03, .05, .08, .10, .10, .08, .05, .03, .02, .02], [.15, .13, .11, .07, .04, .03, .03, .04, .06, .09, .12, .14],
  [1.2, 1.2, 1.3, 1.4, 1.5, 1.5, 1.5, 1.5, 1.5, 1.4, 1.3, 1.2], [.06, .06, .06, .06, .06, .05, .06, .07, .08, .08, .07, .06], r=0.8)
# Pacific ---------------------------------------------------------------------------------------------------------------
# Valparaiso: the summer afternoon southerly ('el sur', 15-25 kn) off the Humboldt current; winter northerly fronts; coastal fog.
W("valparaiso", "Valparaiso", ["Valparaiso"], -33.03, -71.63,
  [15, 14, 13, 11, 10, 10, 10, 11, 12, 13, 14, 15], 1.35, seas((22, 6, 4, 6, 20, 18, 10, 14), (4, 2, 2, 6, 40, 30, 8, 8), south=True),
  [16, 16, 15, 14, 13, 13, 12, 12, 12, 13, 14, 15], [24, 24, 22, 20, 18, 16, 16, 16, 17, 19, 21, 23],
  [.06, .06, .07, .08, .08, .07, .06, .06, .07, .07, .07, .06], [0, 0, 0, 0, .01, .01, .01, .01, 0, 0, 0, 0],
  [0.1, 0.1, 0.2, 0.5, 0.8, 1.0, 1.0, 0.9, 0.6, 0.3, 0.2, 0.1], [.04, .03, .03, .05, .08, .10, .10, .08, .05, .04, .04, .04],
  swell=sw((3.0, 14, 230), (2.0, 13, 220), south=True), ocean=True, r=0.6)
# Honolulu: NE trades (ENE 12-18 kn) ~90% of summer days, less steady in winter when Kona lows bring S-SW winds.
W("honolulu", "Oahu south shore", ["Honolulu", "Oahu"], 21.285, -157.84,
  [11, 12, 13, 14, 14, 15, 16, 16, 14, 13, 13, 12], 1.3, seas((8, 32, 30, 8, 6, 6, 5, 5), (5, 42, 40, 5, 2, 2, 2, 2)),
  [24, 24, 24, 25, 25, 26, 26, 27, 27, 27, 26, 25], [27, 27, 28, 28, 29, 30, 31, 31, 31, 30, 29, 27],
  [0] * 12, [.03, .03, .03, .02, .01, .01, .01, .01, .01, .02, .03, .03],
  [0.6, 0.6, 0.5, 0.3, 0.1, 0, 0, 0, 0, 0.2, 0.4, 0.6], [.04, .04, .03, .03, .02, .02, .03, .03, .02, .02, .03, .04],
  swell=sw((1.6, 11, 60), (1.3, 13, 190)), ocean=True, r=0.8)
# San Francisco Bay: the summer westerly sea breeze through the Golden Gate, 18-25 kn most afternoons May-Aug; fog; light winters.
W("sfbay", "San Francisco Bay", ["San Francisco Bay"], 37.807, -122.447,
  [8, 9, 11, 14, 17, 20, 21, 20, 17, 12, 9, 8], 1.3, seas((12, 6, 8, 14, 16, 16, 16, 12), (2, 1, 1, 2, 6, 40, 44, 4)),
  [11, 11, 12, 12, 13, 14, 15, 16, 16, 15, 13, 11], [14, 16, 17, 18, 19, 21, 21, 22, 23, 22, 17, 14],
  [.08, .06, .05, .06, .10, .15, .20, .22, .14, .08, .08, .10], [.01, .01, .01, .01, 0, 0, 0, 0, 0, .01, .01, .01],
  [1.2, 1.2, 1.0, 0.6, 0.3, 0.1, 0, 0, 0.1, 0.4, 0.9, 1.2], [.06, .06, .06, .06, .08, .12, .14, .12, .06, .04, .05, .06], r=0.5)
# Southern California: afternoon W-WSW sea breeze, May-gray fog, occasional winter Santa Ana (NE).
W("longbeach", "San Pedro Bay", ["Long Beach", "San Pedro"], 33.755, -118.19,
  [7, 8, 9, 10, 10, 10, 10, 10, 9, 8, 7, 7], 1.3, seas((14, 10, 6, 8, 10, 22, 18, 12), (2, 2, 2, 6, 14, 40, 30, 4)),
  [15, 15, 15, 16, 18, 20, 22, 23, 22, 20, 18, 16], [20, 20, 20, 22, 23, 25, 28, 29, 28, 26, 23, 20],
  [.05, .05, .05, .07, .10, .10, .06, .05, .05, .05, .05, .05], [.01, .01, .01, 0, 0, 0, 0, .01, .01, 0, .01, .01],
  [0.8, 0.8, 0.7, 0.4, 0.2, 0, 0, 0, 0.1, 0.3, 0.6, 0.8], [.03, .03, .03, .02, .01, .01, .01, .01, .01, .02, .03, .03],
  swell=sw((1.2, 13, 280), (1.0, 14, 200)), ocean=True, r=0.5)
W("sandiego", "San Diego", ["San Diego"], 32.71, -117.23,
  [7, 7.5, 8.5, 9.5, 9.5, 9.5, 9.5, 9.5, 9, 8, 7, 7], 1.3, seas((12, 10, 8, 8, 10, 20, 20, 12), (3, 1, 1, 4, 10, 30, 40, 11)),
  [15, 15, 16, 17, 18, 20, 22, 22, 21, 19, 17, 16], [20, 20, 20, 21, 22, 23, 25, 27, 26, 24, 22, 20],
  [.06, .06, .06, .08, .12, .12, .08, .06, .06, .06, .05, .05], [.01, .01, .01, 0, 0, 0, 0, .01, .01, 0, .01, .01],
  [0.8, 0.8, 0.7, 0.4, 0.2, 0, 0, 0, 0.1, 0.3, 0.6, 0.8], [.03, .03, .03, .02, .01, .01, .01, .01, .01, .02, .03, .03],
  swell=sw((1.2, 13, 280), (1.0, 14, 200)), ocean=True, r=0.5)
# Puget Sound: summer northerly 'sound breeze' on sunny afternoons; winter southerly storms channelled up the Sound.
W("puget", "Puget Sound", ["Puget Sound", "Seattle"], 47.68, -122.41,
  [10, 10, 10, 9, 8.5, 8.5, 8.5, 8, 7.5, 8.5, 10, 10], 1.4, seas((6, 4, 4, 16, 40, 18, 6, 6), (38, 6, 2, 4, 14, 16, 8, 12)),
  [9, 8, 8, 9, 10, 12, 13, 13, 13, 12, 10, 9], [8, 10, 12, 15, 18, 21, 25, 25, 21, 15, 10, 8],
  [.06, .05, .04, .03, .03, .03, .03, .04, .06, .10, .08, .07], [0, 0, .01, .01, .02, .02, .02, .02, .01, .01, 0, 0],
  [2.0, 1.8, 1.7, 1.4, 1.1, 0.8, 0.5, 0.5, 0.8, 1.3, 1.8, 2.0], [.12, .10, .08, .04, .02, .01, .01, .01, .02, .06, .10, .12], r=0.5)
# English Bay / Strait of Georgia: summer W-NW afternoon breeze; winter SE storms and NE outflow.
W("georgia", "Strait of Georgia", ["Strait of Georgia", "English Bay", "Vancouver"], 49.29, -123.15,
  [10, 10, 10, 10, 10, 10, 10, 9.5, 9, 9, 10, 10], 1.4, seas((10, 12, 20, 22, 10, 8, 8, 10), (4, 2, 2, 6, 8, 16, 40, 22)),
  [8, 7, 8, 9, 11, 14, 16, 16, 14, 12, 10, 9], [7, 8, 10, 14, 17, 20, 22, 22, 19, 14, 9, 6],
  [.06, .05, .04, .03, .03, .02, .02, .03, .05, .09, .08, .07], [0, 0, 0, .01, .01, .01, .01, .01, .01, 0, 0, 0],
  [2.0, 1.8, 1.7, 1.4, 1.1, 0.8, 0.5, 0.5, 0.8, 1.3, 1.8, 2.0], [.10, .09, .07, .04, .02, .01, .01, .01, .02, .05, .08, .10], r=0.5)
# Enoshima / Sagami Bay: winter N-NNE monsoon outflow; summer S-SSW sea breeze, typhoon swell late summer (Tokyo 2020 venue).
W("sagami", "Sagami Bay", ["Enoshima", "Sagami"], 35.30, 139.48,
  [12, 13, 13, 12, 11, 10, 10, 10, 10, 10, 11, 12], 1.4, seas((36, 14, 6, 4, 6, 8, 10, 16), (4, 4, 6, 18, 34, 24, 6, 4)),
  [15, 14, 14, 16, 18, 21, 24, 26, 25, 22, 19, 17], [10, 10, 13, 18, 22, 25, 29, 30, 27, 22, 17, 12],
  [.02, .02, .03, .05, .07, .08, .06, .04, .03, .02, .02, .02], [.01, .01, .02, .04, .06, .07, .10, .10, .08, .04, .02, .01],
  [1.5, 1.5, 1.4, 1.2, 1.0, 0.8, 0.5, 0.5, 0.8, 1.1, 1.3, 1.5], [.08, .08, .08, .05, .04, .04, .05, .07, .08, .06, .06, .07],
  swell=sw((1.0, 8, 170), (1.3, 10, 170)), ocean=True, r=0.5)
# NW Atlantic coast ---------------------------------------------------------------------------------------------------
# Halifax: SW summer flow over cold Scotian Shelf water makes frequent advection fog June-August.
W("halifax", "Halifax approaches", ["Halifax"], 44.64, -63.56,
  [17, 17, 16, 14, 12, 11, 10.5, 10.5, 12, 14, 16, 17], 1.35, seas((16, 8, 6, 8, 10, 16, 18, 18), (6, 4, 4, 10, 22, 34, 12, 8)),
  [3, 2, 2, 4, 7, 11, 15, 17, 16, 12, 8, 5], [0, 0, 4, 9, 15, 20, 23, 23, 19, 13, 7, 2],
  [.06, .07, .10, .14, .20, .25, .25, .20, .12, .08, .06, .06], [0, 0, 0, .01, .02, .03, .04, .04, .02, .01, 0, 0],
  [2.3, 2.2, 2.1, 1.8, 1.5, 1.2, 1.0, 1.1, 1.4, 1.8, 2.2, 2.3], [.25, .22, .18, .10, .05, .03, .02, .03, .07, .13, .20, .25],
  swell=sw((2.0, 9, 150), (1.2, 8, 190)), ocean=True, r=0.6)
W("massbay", "Massachusetts Bay", ["Massachusetts Bay", "Marblehead"], 42.505, -70.845,
  [16, 16, 15, 13, 11.5, 11, 10.5, 10.5, 11.5, 13, 15, 16], 1.35, seas((14, 10, 6, 6, 8, 18, 20, 18), (6, 10, 8, 10, 16, 32, 10, 8)),
  [5, 4, 4, 6, 9, 13, 17, 19, 17, 14, 10, 7], [2, 3, 7, 13, 19, 24, 27, 26, 22, 16, 10, 4],
  [.04, .05, .06, .08, .12, .12, .10, .08, .06, .05, .04, .04], [0, 0, .01, .02, .04, .06, .07, .06, .04, .02, .01, 0], NF,
  [.22, .20, .15, .08, .03, .02, .02, .02, .05, .10, .17, .22], swell=sw((1.2, 8, 70), (0.6, 7, 120)), ocean=True, r=0.5)
# Florida & Caribbean ---------------------------------------------------------------------------------------------------
W("biscayne", "Biscayne Bay", ["Biscayne Bay", "Miami"], 25.765, -80.18,
  [11, 11.5, 12, 12, 11, 9.5, 9.5, 9, 9.5, 11, 12, 11], 1.35, seas((14, 22, 22, 14, 6, 6, 6, 10), (4, 10, 34, 32, 10, 4, 2, 4)),
  [22, 22, 24, 26, 28, 30, 31, 31, 30, 28, 25, 23], [24, 25, 26, 28, 30, 32, 32, 33, 32, 29, 27, 25],
  [.01] * 12, [.03, .03, .05, .08, .20, .40, .40, .42, .35, .15, .05, .03],
  [1.2, 1.2, 1.0, 0.6, 0.3, 0, 0, 0, 0.1, 0.4, 0.9, 1.1], [.04, .04, .04, .03, .02, .02, .02, .03, .05, .05, .05, .04], r=0.5)
W("keywest", "Florida Straits", ["Florida Straits", "Key West"], 24.56, -81.81,
  [12, 12.5, 13, 13, 12, 11, 10.5, 10, 10.5, 12, 13, 12.5], 1.3, seas((12, 34, 30, 12, 4, 2, 2, 4), (2, 10, 40, 34, 8, 2, 2, 2)),
  [22, 23, 24, 26, 28, 30, 31, 31, 30, 28, 26, 23], [24, 25, 26, 28, 30, 31, 32, 32, 31, 29, 27, 25],
  [.01] * 12, [.02, .02, .03, .05, .10, .25, .25, .28, .25, .10, .03, .02],
  [1.1, 1.1, 0.9, 0.5, 0.2, 0, 0, 0, 0.1, 0.3, 0.8, 1.0], [.05, .05, .05, .04, .02, .02, .02, .03, .06, .06, .06, .05],
  swell=sw((1.0, 7, 70), (0.7, 6, 110)), ocean=True, r=0.5)
# Leeward Islands: the trades, strongest as the December-January 'Christmas winds' (20-25 kn), lightest Sept-Oct; hurricane season.
W("antigua", "Antigua", ["Antigua", "English Harbour"], 17.005, -61.765,
  [18, 17, 16, 15, 15, 16, 16, 14, 12, 12, 14, 18], 1.3, seas((2, 40, 48, 6, 1, 1, 1, 1), (1, 20, 56, 20, 1, 1, 1, 0)),
  [26, 26, 26, 27, 27, 28, 28, 29, 29, 29, 28, 27], [28, 28, 29, 29, 30, 31, 31, 31, 31, 31, 30, 29],
  [0] * 12, [.05, .04, .03, .04, .06, .08, .10, .12, .14, .12, .10, .07],
  [0.3, 0.3, 0.2, 0.1, 0, 0, 0, 0, 0, 0.1, 0.2, 0.3], [.04, .03, .02, .02, .02, .02, .03, .04, .06, .05, .04, .04],
  swell=sw((1.8, 8, 70), (1.6, 8, 90)), ocean=True, r=0.6)
W("stthomas", "Virgin Islands", ["St. Thomas", "Virgin Islands"], 18.335, -64.93,
  [16, 16, 15, 14, 14, 15, 15, 13, 11, 11, 13, 16], 1.3, seas((2, 40, 48, 6, 1, 1, 1, 1), (1, 18, 58, 20, 1, 1, 1, 0)),
  [26, 26, 26, 27, 27, 28, 28, 29, 29, 29, 28, 27], [28, 28, 29, 29, 30, 31, 31, 32, 31, 31, 30, 29],
  [0] * 12, [.05, .04, .03, .04, .06, .08, .10, .12, .14, .12, .10, .07],
  [0.3, 0.3, 0.2, 0.1, 0, 0, 0, 0, 0, 0.1, 0.2, 0.3], [.04, .03, .02, .02, .02, .02, .03, .04, .06, .05, .04, .04],
  swell=sw((1.7, 8, 70), (1.4, 8, 90)), ocean=True, r=0.6)
# Australia & New Zealand -----------------------------------------------------------------------------------------------
# Sydney: summer NE sea breeze (12-18 kn) and southerly busters behind fronts; winter W-NW.
W("sydney", "Sydney Harbour", ["Sydney"], -33.873, 151.232,
  [13, 13, 12, 11, 10, 10, 11, 11, 12, 13, 13, 13], 1.4, seas((6, 4, 4, 6, 12, 16, 30, 22), (12, 34, 12, 10, 18, 4, 4, 6), south=True),
  [23, 24, 23, 22, 20, 19, 18, 17, 18, 19, 20, 22], [26, 26, 25, 23, 20, 18, 17, 18, 20, 22, 24, 25],
  [.02, .02, .03, .04, .06, .06, .06, .04, .03, .02, .02, .02], [.12, .10, .08, .05, .03, .02, .02, .02, .04, .07, .10, .12],
  [1.0, 0.9, 0.8, 0.8, 0.9, 1.0, 1.1, 1.1, 1.0, 1.0, 1.0, 1.0], [.05, .05, .05, .05, .06, .07, .07, .07, .06, .05, .05, .05], r=0.5)
# Hobart: the roaring-forties NW-W, gusty off Mt Wellington; summer afternoon SE sea breeze up the Derwent.
W("hobart", "River Derwent", ["Hobart", "Derwent"], -42.885, 147.335,
  [13, 12, 11, 11, 11, 11, 12, 13, 14, 14, 14, 13], 1.45, seas((16, 4, 2, 4, 6, 10, 24, 34), (8, 6, 4, 22, 16, 10, 14, 20), south=True),
  [16, 16, 15, 14, 13, 12, 11, 11, 11, 12, 13, 15], [22, 22, 20, 17, 14, 12, 12, 13, 15, 17, 19, 21],
  [.02, .02, .03, .04, .06, .06, .06, .04, .03, .02, .02, .02], [.04, .03, .02, .01, .01, 0, 0, 0, .01, .02, .03, .04],
  [1.4, 1.4, 1.5, 1.6, 1.7, 1.7, 1.8, 1.8, 1.8, 1.7, 1.6, 1.5], [.08, .07, .07, .08, .09, .10, .11, .12, .12, .11, .10, .09], r=0.5)
# Fremantle: the 'Fremantle Doctor' SW sea breeze (15-25 kn) on most summer afternoons; winter NW frontal gales.
W("fremantle", "Fremantle / Gage Roads", ["Fremantle"], -32.06, 115.74,
  [17, 17, 15, 13, 12, 13, 13, 13, 13, 14, 15, 16], 1.35, seas((20, 10, 6, 6, 8, 16, 16, 18), (2, 2, 6, 16, 26, 40, 6, 2), south=True),
  [22, 23, 22, 21, 20, 19, 18, 18, 18, 19, 20, 21], [31, 32, 30, 26, 23, 20, 19, 20, 21, 24, 27, 29],
  [.01, .01, .02, .03, .04, .05, .04, .03, .02, .01, .01, .01], [.02, .02, .02, .03, .04, .05, .05, .04, .03, .02, .02, .02],
  [0.2, 0.2, 0.4, 0.8, 1.3, 1.6, 1.7, 1.6, 1.3, 0.8, 0.4, 0.2], [.03, .03, .04, .06, .10, .12, .13, .12, .08, .05, .03, .03],
  swell=sw((2.8, 14, 230), (1.6, 12, 230), south=True), ocean=True, r=0.6)
# Auckland: prevailing SW; NE sea breezes onto the Waitemata on settled summer afternoons.
W("hauraki", "Hauraki Gulf", ["Hauraki Gulf", "Waitemata", "Auckland"], -36.84, 174.765,
  [12, 12, 12, 12, 12, 13, 14, 14, 14, 14, 13, 12], 1.4, seas((6, 6, 4, 4, 8, 34, 26, 12), (8, 22, 10, 6, 8, 22, 16, 8), south=True),
  [21, 21, 21, 19, 17, 15, 14, 14, 15, 16, 18, 20], [24, 25, 23, 21, 18, 16, 15, 15, 17, 18, 20, 22],
  [.02, .02, .03, .04, .06, .06, .06, .04, .03, .02, .02, .02], [.04] * 12,
  [1.2, 1.2, 1.3, 1.5, 1.6, 1.7, 1.8, 1.8, 1.7, 1.6, 1.4, 1.3], [.04, .04, .05, .06, .07, .08, .09, .09, .08, .07, .06, .05], r=0.5)
# Asia ------------------------------------------------------------------------------------------------------------------
# Hong Kong: winter NE monsoon (E-NE, fresh), spring fog, summer SW monsoon with thunderstorms and typhoons (HKO normals).
W("hongkong", "Hong Kong waters", ["Hong Kong", "Victoria Harbour"], 22.285, 114.18,
  [16, 15, 13, 12, 11, 12, 12, 11, 13, 16, 17, 16], 1.35, seas((12, 40, 34, 6, 2, 2, 2, 2), (2, 6, 20, 14, 18, 32, 6, 2)),
  [18, 18, 20, 23, 26, 28, 29, 29, 28, 26, 23, 20], [19, 19, 22, 25, 29, 31, 32, 32, 31, 28, 25, 21],
  [.04, .08, .12, .10, .04, .02, .01, .01, .01, .01, .02, .03], [.02, .03, .06, .12, .20, .25, .25, .25, .18, .08, .03, .02],
  [1.0, 1.0, 1.0, 0.8, 0.5, 0.2, 0, 0, 0.2, 0.5, 0.8, 1.0], [.05, .04, .03, .02, .02, .04, .06, .07, .07, .05, .05, .05], r=0.5)
# Singapore Strait: NE monsoon Dec-Mar (NNE 8-12 kn), light SW monsoon Jun-Sep (S-SE) with pre-dawn 'Sumatra' squalls (W); inter-monsoon calms and storms.
W("singapore", "Singapore Strait", ["Singapore"], 1.265, 103.83,
  [9, 9.5, 8, 6, 6, 7, 7.5, 7.5, 7, 6, 6, 8], 1.5, seas((24, 40, 10, 4, 2, 2, 6, 12), (2, 4, 10, 30, 30, 14, 6, 4)),
  [27, 27, 28, 29, 30, 30, 29, 29, 29, 29, 29, 28], [30, 31, 32, 32, 32, 31, 31, 31, 31, 31, 31, 30],
  [0] * 12, [.20, .15, .20, .30, .30, .25, .25, .25, .28, .30, .35, .30],
  [0] * 12, [.01, .01, .01, .01, .02, .03, .03, .03, .02, .01, .01, .01], r=0.5)

sources = [
  "NOAA NDBC station climatic summaries (45012, 45135, 45005, 45142, 45007, 45002, 45008, 45003, 44097, 44017, 44025, 44009, 41048): https://www.ndbc.noaa.gov/",
  "Grimsby buoy statistics (W Lake Ontario, annual W 276 deg / 9 kn): https://www.windfinder.com/windstatistics/grimsby_ontario",
  "GLERL long-term average surface water temperature (per lake, daily): https://apps.glerl.noaa.gov/erddap/info/glerlLTAvgTemp/index.html",
  "Lake Michigan July buoy climatology for the Chicago-Mackinac race: https://www.lakeeriewx.com/CaseStudies/CYCMacClimatology/CYCMacClimatology.html",
  "Sills et al. 2011, lake breezes in the southern Great Lakes (90% of summer days): https://acp.copernicus.org/articles/11/7955/2011/",
  "Lake Champlain low-level jets and channeling: https://lakechamplaincommittee.org/learn/lake-look/low-leveljet",
  "November gales: https://en.wikipedia.org/wiki/November_gale",
  "Narragansett Bay local knowledge (SW sea breeze 215-255): https://www.northsails.com/blogs/north-sails-blog/experts-local-knowledge-mike-marshall",
  "Annapolis spring/early-summer patterns: https://www.sailingworld.com/regatta-series/annapolis-weather-for-the-lands-end-nood",
  "Bermuda June averages: https://weatherspark.com/m/150205/6/Average-Weather-in-June-in-Bermuda",
  "Gulf Stream primer for the Newport-Bermuda race: https://bermudarace.com/wp-content/uploads/2024/04/A-Gulf-Stream-Primer2updated-2023.pdf",
  "Cowes Week sea breeze (Yachting World): https://www.yachtingworld.com/cowes-week/cowes-week-sea-breeze-65633",
  "Local wind effects at Cowes Week (SailJuice): https://sailjuice.com/articles/Managing-the-Local-Wind-Effects-while-Racing-at-Aberdeen-Asset-Management-Cowes-Week",
  "Kiel Week weather (Yacht): https://www.yacht.de/en/kiel-week/kieler-woche-the-weather-reliably-changeable/",
  "Kiel lighthouse wind statistics: https://www.windfinder.com/windstatistics/kiel_lighthouse",
  "Mistral: https://en.wikipedia.org/wiki/Mistral_(wind) ; sailing in the Mistral: https://esys.org/wetter/mistrale.html",
  "Palma embat sea breeze (52 Super Series): https://www.52superseries.com/transition-time",
  "Gregale: https://en.wikipedia.org/wiki/Gregale",
  "Lisbon/Cascais nortada: https://www.math.tecnico.ulisboa.pt/~sgutten/Lisbon-Windsurfing.html ; https://www.windfinder.com/windstatistics/cascais_tide",
  "Cape Doctor: https://en.wikipedia.org/wiki/Cape_Doctor ; AMS glossary southeaster: https://glossary.ametsoc.org/wiki/southeaster/",
  "Pampero: https://en.wikipedia.org/wiki/Pampero_(wind) ; Sudestada: https://en.wikipedia.org/wiki/Sudestada",
  "Valparaiso wind statistics: https://www.windfinder.com/windstatistics/valparaiso_1",
  "Climate of Hawaii (trade-wind frequency): https://en.wikipedia.org/wiki/Climate_of_Hawaii ; NCEI engineering weather data Honolulu: https://www.ncei.noaa.gov/pub/data/EngineeringWeatherData_CDROM/engwx/honolulu_hi.pdf",
  "San Francisco Bay summer winds (Bay Crossings): https://www.baycrossings.com/the-winds-of-summer/ ; Latitude 38: https://www.latitude38.com/lectronic/ferocious-summer-winds-san-francisco-bay",
  "Seattle summertime pattern (KOMO): https://komonews.com/weather/faq/what-is-seattles-usual-summertime-pattern",
  "Fremantle Doctor: https://en.wikipedia.org/wiki/Fremantle_Doctor ; BoM: https://media.bom.gov.au/social/blog/2132/meet-the-locals-when-the-weather-gives-the-place-character/",
  "Southerly buster: https://en.wikipedia.org/wiki/Southerly_buster",
  "Waitemata Harbour weather (Boating NZ, SailGP): https://www.boatingnz.co.nz/2026/02/sailgp-waitemata-harbour-weather-report",
  "Understanding wind in the West Indies (Christmas winds): https://www.cruisingworld.com/destinations/understanding-west-indies-wind/",
  "Hong Kong Observatory monthly normals 1991-2020: https://www.hko.gov.hk/en/cis/normal/1991_2020/normals.htm",
  "Sumatra squall: https://en.wikipedia.org/wiki/Sumatra_squall",
  "Enoshima Olympic venue conditions: https://sailing.org/2018/09/11/day-2-morning-report-how-to-follow-world-cup-series-round-1-enoshima/",
]
for r in R:
    for k in ("spd", "gust", "water", "air", "fog", "storm", "fronts", "gale"): assert len(r[k]) == 12, (r["id"], k)
    assert len(r["dirs"]) == 12
out = os.path.join(os.path.dirname(__file__), "..", "data", "climate.json")
json.dump({"note": __doc__.strip(), "sources": sources, "regions": R}, open(out, "w"), separators=(",", ":"))
print("wrote", out, len(R), "regions")
