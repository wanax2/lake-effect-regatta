#!/bin/bash
# tools/shot.sh out.png [godot user args...]  — one screenshot with a clean temp data dir (no saved settings/season)
OUT=$1; shift
D=$(mktemp -d); for f in ${DATA:-/home/claude/data}/*; do ln -s $f $D/; done
cd "$(dirname "$0")/../project"
LFX_DATA=$D timeout ${TMO:-900} xvfb-run -a -s "-screen 0 ${RES:-1600x900}x24" /opt/godot/godot --rendering-driver ${DRV:-opengl3} --resolution ${RES:-1600x900} --path . -- --shot=$OUT "$@" 2>&1 | grep -vE "^\s*$|Vulkan|vulkan|lavapipe|Godot Engine|OpenGL" | tail -25
rm -rf $D
