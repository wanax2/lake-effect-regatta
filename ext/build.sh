#!/bin/bash
# Builds the GDExtension for Linux and Windows. GCPP = godot-cpp checkout with built static libs.
#   ext/build.sh [linux|win]
set -e
GCPP=${GCPP:-/tmp/gcpp}
cd "$(dirname "$0")"
INC="-I. -Isim -Ithird_party -I$GCPP/include -I$GCPP/gen/include -I$GCPP/gdextension"
SRC="lfx_ext.cpp lfx_game.cpp lfx_world.cpp lfx_boats.cpp sim/liveweather.cpp sim/scenery.cpp sim/crew.cpp sim/ai.cpp sim/boatmodel.cpp sim/depth.cpp sim/env.cpp sim/geo.cpp sim/meshgen.cpp sim/physics.cpp sim/platform.cpp sim/race.cpp sim/terrainwind.cpp"
OUT=../project/bin; mkdir -p $OUT ../build/linux ../build/win
build() { # $1 compiler, $2 objdir, $3 flags. Rebuilds an object when its source or ANY header is newer
  # (a stale object with an old struct layout corrupts memory at run time).
  local objs="" fail=0
  for s in $SRC; do o=../build/$2/$(basename ${s%.cpp}).o; objs="$objs $o"
    if [ ! -f $o ] || [ $s -nt $o ] || [ -n "$(find . sim -maxdepth 1 -name '*.h' -newer $o -print -quit)" ]; then echo "  $1 $s"; ( $1 -std=c++17 -O2 -fPIC -fvisibility=hidden -DNDEBUG $3 $INC -c $s -o $o 2>&1 | grep -E "error|Error" | head -20 ) & fi
    while [ $(jobs -r | wc -l) -ge 2 ]; do sleep 0.2; done
  done; wait; OBJS="$objs"
}
if [ "$1" != "win" ]; then
  build g++ linux ""
  g++ -shared -o $OUT/liblfx.linux.x86_64.so $OBJS $GCPP/bin/libgodot-cpp.linux.template_release.x86_64.a -static-libstdc++ -static-libgcc -lpthread
fi
if [ "$1" != "linux" ]; then
  build x86_64-w64-mingw32-g++ win "-DWIN32_LEAN_AND_MEAN -DNOMINMAX"
  x86_64-w64-mingw32-g++ -shared -o $OUT/liblfx.windows.x86_64.dll $OBJS $GCPP/bin/libgodot-cpp.windows.template_release.x86_64.a -static -static-libstdc++ -static-libgcc -Wl,--no-undefined -lwinhttp
  x86_64-w64-mingw32-strip $OUT/liblfx.windows.x86_64.dll
fi
ls -la $OUT
