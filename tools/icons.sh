#!/bin/bash
# Regenerate the standalone SVGs from Aster's own parametric paths.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d);trap 'rm -rf "$D"' EXIT
flags=$(pkg-config --cflags webkit2gtk-4.1)
if [[ -n ${H:-} ]]; then flags="-I$H/usr/include $flags ${flags//-I\/usr\//-I$H\/usr\/}"; fi
gcc -O2 -ffunction-sections -Wl,--gc-sections $flags tools/icons.c apps/draw.c apps/atlas.c $(pkg-config --libs cairo-svg) -lm -o "$D/draw"
mkdir -p artwork/icons
"$D/draw" artwork/icons
