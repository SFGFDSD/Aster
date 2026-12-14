#!/bin/bash
# Rebuild the applications and OS in a dedicated directory on Debian 13 amd64.
# This is a host build; neither the host kernel nor a host root tree is staged.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=${WORK:-/var/tmp/aster-0.12.0-dev.1}
mkdir -p "$WORK"
WORK=$(cd "$WORK" && pwd)
[[ $WORK != / && $WORK != "$ROOT" && $WORK != "$HOME" && ! $WORK =~ [[:space:]] ]] || { echo 'Use a separate WORK directory without whitespace' >&2; exit 2; }
JOBS=${JOBS:-2}
arch=x86_64-linux-gnu
[[ $(uname -m) == x86_64 ]] || { echo 'Requires native amd64 GNU/Linux' >&2; exit 2; }
check(){ printf '%s  %s\n' "$1" "$2" | sha256sum --check; }
extract_lwip(){
  local a="$ROOT/third-party/lwip_2.2.1+dfsg1.orig.tar.xz"
  check 83729c274c499d3348e9fbbe043a3113f3fa8953e7efddc7c21c7fcbb1f2b7b1 "$a"
  if [[ ! -f $WORK/lwip/src/core/init.c ]]; then
    mkdir -p "$WORK/lwip"
    tar --strip-components=1 -C "$WORK/lwip" -xJf "$a"
  fi
}
mesa(){
  [[ -e $WORK/soft/usr/lib/$arch/dri/swrast_dri.so ]] && return 0
  local a="$WORK/mesa_22.3.6.orig.tar.gz"
  if [[ ! -f $a ]]; then
    curl -fsSL --retry 2 'https://deb.debian.org/debian/pool/main/m/mesa/mesa_22.3.6.orig.tar.gz' -o "$a.part"
    mv "$a.part" "$a"
  fi
  check 737cb8e5d380ce1a0ad01fb8b74db7f27303435c353e753d2302e8cf3927bad2 "$a"
  tar -C "$WORK" -xzf "$a"
  CFLAGS='-O1 -g0' CXXFLAGS='-O1 -g0' meson setup "$WORK/mbuild" "$WORK/mesa-22.3.6" \
    --prefix=/usr --libdir=lib/$arch --buildtype=plain -Db_ndebug=true \
    -Dgallium-drivers=swrast -Dvulkan-drivers= -Dplatforms= -Dglx=disabled \
    -Degl=enabled -Dopengl=true -Dgles1=disabled -Dgles2=enabled \
    -Dgbm=disabled -Dllvm=disabled -Dshared-glapi=enabled -Dglvnd=false \
    -Dgallium-va=disabled -Dgallium-vdpau=disabled -Dgallium-xa=disabled \
    -Dbuild-tests=false -Dvalgrind=disabled -Dlibunwind=disabled -Dlmsensors=disabled
  ninja -C "$WORK/mbuild" -j"${MESA_JOBS:-1}"
  DESTDIR="$WORK/soft" meson install -C "$WORK/mbuild" --strip
}
apps(){
  # Optional overlay for a development machine on which the GTK packages
  # have been extracted locally, rather than installed by apt-get.
  local inc=() ld=() flags libs
  if [[ -n ${H:-} ]]; then
    inc=("-I$H/usr/include")
    ld=("-L$H/usr/lib/$arch")
  fi
  for group in webkit2gtk-4.1 gstreamer-base-1.0; do
    flags=$(pkg-config --cflags "$group")
    if [[ -n ${H:-} ]]; then flags="$flags ${flags//-I\/usr\//-I$H\/usr\/}"; fi
    libs=$(pkg-config --libs "$group")
    if [[ $group == webkit* ]]; then
      gcc -O2 -Wall "${inc[@]}" $flags "$ROOT/tools/compile_rules.c" "${ld[@]}" \
          ${libs//-latk-1.0/-l:libatk-1.0.so.0} -o "$WORK/compile-rules"
      # The app exports physical keyboard lookup hooks to the dynamic GTK library.
      gcc -O2 -ffile-prefix-map="$ROOT"=/aster-src -ffile-prefix-map="$WORK"=/aster-build -ffile-prefix-map="${H:-$ROOT}"=/ -Wall -Wno-deprecated-declarations -Wno-misleading-indentation \
          -Wl,--export-dynamic "${inc[@]}" $flags "$ROOT"/apps/{desktop,editor,web,browser,library,draw,files,keyboard,display,integration,preferences,notes,archive,sites,favicon,webstore,profile,atlas,vault,looks,shelf,rules,enhance}.c \
          "${ld[@]}" ${libs//-latk-1.0/-l:libatk-1.0.so.0} -lpangoft2-1.0 -lfontconfig -lm -lz -lwebp -lsqlite3 -o "$WORK/aster"
    else
      gcc -O2 -Wall -fPIC -shared "${inc[@]}" $flags "$ROOT/apps/sound.c" \
          "${ld[@]}" $libs -o "$WORK/libgstastersink.so"
    fi
  done
}
media(){
  python3 "$ROOT/tools/wallpaper.py" "$WORK"
  python3 "$ROOT/tools/skies.py" "$WORK"
  python3 "$ROOT/tools/orbit.py" "$WORK"
}
kernel(){ extract_lwip; make --no-print-directory -C "$ROOT" WORK="$WORK" -j"$JOBS" kernel; }
# Incremental/reference route: no user data is read from the base and no
# guest executables are ever run by the host. Rebuild kernel, apps and artwork.
from08(){
  : "${BASE08:?Set BASE08 to a separate, powered-off, known-good 0.8 VDI}"
  [[ ! -e $WORK/root && ! -L $WORK/root ]] || { echo 'Use a fresh WORK' >&2; exit 2; }
  python3 "$ROOT/tools/base_runtime.py" "$WORK" "$BASE08"
  kernel; apps
  python3 "$ROOT/tools/skies.py" "$WORK"
  python3 "$ROOT/tools/base_runtime.py" "$WORK"
  image
}
stage(){
  if [[ -e $WORK/root || -L $WORK/root ]]; then
    [[ -f $WORK/root/system/aster && ! -L $WORK/root ]] || { echo 'Refusing to remove a non-Aster runtime tree' >&2; exit 2; }
    rm -r -- "$WORK/root"
  fi
  xz -dc "$ROOT/third-party/NOTICES.txt.xz" > "$WORK/third-party.txt"
  python3 "$ROOT/tools/runtime.py" "$WORK"
  python3 "$ROOT/tools/base_runtime.py" "$WORK"
}
image(){
  # No in-place writes to a previously booted disk by default.
  if [[ -e $WORK/aster.raw || -e $WORK/Aster.vdi || -e $WORK/Aster.vbox ||
        -L $WORK/aster.raw || -L $WORK/Aster.vdi || -L $WORK/Aster.vbox ]]; then
    echo 'Output exists. Move the old disk(s) to preserve your data first.' >&2; exit 2
  fi
  python3 "$ROOT/tools/disk.py" "$WORK"
  python3 "$ROOT/tools/verify.py" --clean "$WORK/aster.raw" | tee "$WORK/verify-raw.log"
  awk '/^Fixed region SHA256:/{print $4}' "$WORK/verify-raw.log" > "$WORK/SYSTEM.id"
  qemu-img convert -f raw -O vdi "$WORK/aster.raw" "$WORK/Aster.vdi"
  qemu-img compare -f raw -F vdi "$WORK/aster.raw" "$WORK/Aster.vdi"
  python3 "$ROOT/tools/vm.py" "$WORK/Aster.vdi" "$WORK/Aster.vbox"
  qemu-img check -f vdi "$WORK/Aster.vdi"
  python3 "$ROOT/tools/verify.py" --clean --system "$WORK/SYSTEM.id" --profile --vm "$WORK/Aster.vbox" "$WORK/Aster.vdi"
  (cd "$WORK"; sha256sum Aster.vdi Aster.vbox >SHA256SUMS; sha256sum aster.raw; cat SHA256SUMS)
}
case ${1:-all} in
  kernel|apps|media|mesa|stage|image|from08) "$1" ;;
  all) kernel; mesa; apps; media; stage; image ;;
  *) echo "Usage: WORK=/path/to/new/dir $0 {all|kernel|mesa|apps|media|stage|image|from08}" >&2; exit 2 ;;
esac
