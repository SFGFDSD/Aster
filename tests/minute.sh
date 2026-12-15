#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -f -- "$work/minute"; rmdir -- "$work"' EXIT
flags=$(pkg-config --cflags webkit2gtk-4.1)
if [ -n "${H:-}" ];then flags="-I$H/usr/include $flags ${flags//-I\/usr\//-I$H\/usr\/}";fi
# shellcheck disable=SC2086
gcc -O2 -Wall -Wno-deprecated-declarations -Iapps $flags -ffunction-sections -fdata-sections \
    -Wl,--gc-sections tests/minute.c apps/preferences.c -o "$work/minute"
"$work/minute"
