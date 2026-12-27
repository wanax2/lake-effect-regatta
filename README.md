# Lake Effect Regatta

A sailing simulator and racing game for Windows: the Great Lakes, the Finger Lakes and harbours round the world, with
real charted depths, terrain that bends the wind, weather, many boat classes, and AI fleets that race under the
Racing Rules of Sailing.

Status: alpha. Each tagged commit (`alpha4` ... ) is a build that was played.

## What is in it

- Buoy races, a season, distance races, time trials, match and team racing, free sailing.
- 73 venues, with real hills from satellite elevation data; dinghies, keelboats, big boats, offshore boats and multihulls, scored one-design or on handicap
  (PHRF / Portsmouth).
- Racing rules with penalties, protests and a hearing.
- A sailing school: lessons on how a race works, the right-of-way rules and tactics, with questions, drills and
  rules situations you sail yourself.
- A top-down tactics view that is a map (land, roads, harbours, place names) and tilts into 3D.

## Playing it

Download the zip from the Releases page, unzip it anywhere and run `LakeEffectRegatta.exe`. Keep the `data` folder
and the `.dll` beside the exe. The zip's `README.txt` lists the controls.

## Building it

- Godot 4.7.2 project in `project/` (GDScript and shaders).
- C++ simulator and GDExtension in `ext/` (built against godot-cpp 4.5): `ext/build.sh linux` or `ext/build.sh win`.
- Simulator tests in `tests/` (`tests/build.sh <name>`), which need the game's `data` folder (`LFX_DATA=<data>/`).
- The `data` folder is not in this repository (it is about 180 MB); take it from a release zip. The scripts that
  made it from the sources below are in `tools/`.
- `reference/` holds the earlier C++ versions this port grew from.

## Credits

Game data (in the release zip, not in this repository):

- Depths and navigation aids: NOAA Electronic Navigational Charts; NOAA NCEI Great Lakes bathymetry; NYSDEC survey of
  Seneca Lake.
- Harbour structures, buildings, roads and land use: (c) OpenStreetMap contributors, available under the Open Database
  License (ODbL) 1.0 - https://www.openstreetmap.org/copyright
- World shorelines: GSHHG. World bathymetry: Natural Earth.
- Land elevation: USGS elevation data and SRTM30_PLUS.
- Terrain for the wind model, and the shoreline and land cover of Messalonskee Lake: Copernicus DEM GLO-30, (c) DLR e.V.
  2010-2014 and (c) Airbus Defence and Space GmbH 2014-2018, provided under COPERNICUS by the European Union and ESA.

Code:

- Godot Engine and godot-cpp (MIT).
- nlohmann/json (MIT) and stb_image (public domain / MIT) in `ext/third_party`.

Written with Claude (Anthropic).

## Licence

The code in this repository is under the MIT licence (see `LICENSE`): anyone may use, change and share it, provided the
copyright notice stays with it. The game data in the release zips keeps the terms of its sources, listed under Credits.
