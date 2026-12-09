#!/usr/bin/env bash
# Package the Mach-O executable and its compiled library into a local app.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
build=$(cd "$1" && pwd)
app=${2:-"$build/Halo 3.app"}
for input in halo3 halo3.metallib; do
  [[ -s "$build/$input" ]] || { echo "Missing $build/$input" >&2; exit 1; }
done
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
install -m755 "$build/halo3" "$app/Contents/MacOS/halo3"
install -m644 "$build/halo3.metallib" "$app/Contents/Resources/halo3.metallib"
install -m644 "$here/Info.plist" "$app/Contents/Info.plist"
nav_dir=${HALO3_NAVMESH_DIR-"$root/tmp/mp_bots/navmeshes"}
nav_count=0
if [[ -n $nav_dir && -d $nav_dir ]]; then
  mkdir -p "$app/Contents/Resources/navmeshes"
  for nav in "$nav_dir"/*.nav; do
    [[ -f $nav ]] || continue
    install -m644 "$nav" "$app/Contents/Resources/navmeshes/"
    nav_count=$((nav_count + 1))
  done
fi
if (( nav_count == 0 )) && [[ -n ${HALO3_NAVMESH_DIR:-} ]]; then
  echo "Requested bot navmeshes (*.nav) are missing in: $nav_dir" >&2
  exit 1
fi
if [[ $(uname -s) == Darwin ]]; then
  codesign --force --sign - "$app"
  codesign --verify --strict "$app"
fi
echo "$app"
