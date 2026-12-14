#!/bin/bash
# Compare against the pre-change formula; timing only uses the drawing thread.
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -f -- "$work/shadow"; rmdir -- "$work"' EXIT
flags=$(pkg-config --cflags webkit2gtk-4.1)
if [ -n "${H:-}" ];then flags="-I$H/usr/include $flags ${flags//-I\/usr\//-I$H\/usr\/}";fi
# shellcheck disable=SC2086
gcc -O2 -Wall -Wno-deprecated-declarations -Iapps $flags -ffunction-sections -fdata-sections \
    -Wl,--gc-sections tests/shadow.c apps/draw.c $(pkg-config --libs pangocairo pangoft2 fontconfig cairo) -lm -o "$work/shadow"
"$work/shadow"
