#!/bin/bash
# Headless sim tests -> /tmp/lfxt/<name>. Usage: tests/build.sh [name...]   (default: all)
cd "$(dirname "$0")"; mkdir -p /tmp/lfxt
CORE="src/ai.cpp src/terrainwind.cpp src/geo.cpp src/depth.cpp src/physics.cpp src/env.cpp src/race.cpp src/platform.cpp src/liveweather.cpp"
T=${@:-sim_test ai_metrics ai_scenarios start_test rules_test climate_test venues_test liveweather_test}
for t in $T; do g++ -O2 -std=c++17 -Ithird_party -o /tmp/lfxt/$t $CORE sim/$t.cpp 2>&1 | grep -E "error|undefined" | head -5 & done; wait; ls /tmp/lfxt
