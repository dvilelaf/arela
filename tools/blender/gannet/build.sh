#!/usr/bin/env bash
# Rebuilds a bird and checks it: the gannet, or with BIRD=<folder of tools/blender> another. Usage:
#   build.sh                 textures, mesh, rig, actions and FBX into assets/<bird>/, then the checks
#   build.sh check           only the checks on the exported files
#   build.sh shots [name..]  review renders into ~/.cache/arela/shots/<bird>/
#   build.sh review [name..] rebuild, check and render in one go
# BIRD_OUT=<folder> writes and checks the files there instead of in assets/<bird>/.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
export BIRD=${BIRD:-gannet}
mkdir -p ~/.cache/arela/derived/"$BIRD"
# everything runs inside one heavy job, so the machine is reserved only once
[ -n "${BIRD_HEAVY:-}" ] || BIRD_HEAVY=1 exec "$root/scripts/heavy" 4 "blender-$BIRD" "$here/build.sh" "$@"
run() { # run <script> [args]
  local script=$1; shift
  flatpak run "--filesystem=$root" "--filesystem=$HOME/.cache/arela" "--env=BIRD_OUT=${BIRD_OUT:-}" "--env=BIRD=$BIRD" \
    org.blender.Blender -b --python-exit-code 1 -P "$here/$script" -- "$@"
}
what=${1:-all}; [ $# -eq 0 ] || shift
case $what in
  all) run build.py; run check.py ;;
  check) run check.py ;;
  shots) run render.py "$@" ;;
  review) run build.py; run check.py || true; run render.py "$@" ;;
  *) sed -n '2,7p' "$0" >&2; exit 2 ;;
esac
