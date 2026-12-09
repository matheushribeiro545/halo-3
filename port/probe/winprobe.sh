#!/usr/bin/env bash
# port/probe/winprobe.sh: cross-link the playable 0-stub Windows PE (x86_64 or i686) halo3_probe.exe
# from a configured build-pc/win64 (or win) tree + port/probe/extra.
#
# Prerequisites:
#   cmake -S port/build -B build-pc/win64 -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=port/build/toolchains/x86_64-windows-msvc.cmake
#   ninja -C build-pc/win64
#
# Output: ${WINPROBE_OUT:-build-pc/win64/probe}/halo3_probe.exe
set -euo pipefail
script_dir=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$script_dir/../.." && pwd)
tree=${WINPROBE_TREE:-$repo}
build=${WINPROBE_BUILD:-$repo/build-pc/win64}
src=${WINPROBE_SRC:-$repo/port/probe}
here=${WINPROBE_OUT:-$build/probe}
out=$here/stage1
jobs=${WINPROBE_JOBS:-8}
proc=$(sed -n 's/^CMAKE_SYSTEM_PROCESSOR:[A-Z]*=//p' "$build/CMakeCache.txt")
arch=i686
if [ "$proc" = x86_64 ] || grep -q 'x86_64-windows-msvc' "$build/CMakeCache.txt" || \
   grep -q -- '--target=x86_64-' "$build/build.ninja"; then
  arch=x86_64
fi
if [ "$arch" = x86_64 ]; then
  target=x86_64-pc-windows-msvc
else
  target=i686-pc-windows-msvc
fi
mkdir -p "$out" "$here/obj"

# Locate mingw-w64 runtime libs matching the target architecture.
if [ "$arch" = x86_64 ]; then
  mingw=${MINGW64_LIB:-}
  if [ -z "$mingw" ]; then
    for d in \
      /opt/mingw64/lib \
      /usr/x86_64-w64-mingw32/sys-root/mingw/lib \
      /usr/x86_64-w64-mingw32/lib \
      /usr/lib/x86_64-w64-mingw32; do
      if [ -f "$d/libmsvcrt.a" ]; then mingw=$d; break; fi
    done
  fi
  [ -n "$mingw" ] && [ -f "$mingw/libmsvcrt.a" ] || {
    echo "winprobe: 64-bit libmsvcrt.a not found (install mingw64-crt / gcc-mingw-w64-x86-64 or set MINGW64_LIB)" >&2
    exit 1
  }
else
  mingw=${MINGW_LIB:-}
  if [ -z "$mingw" ]; then
    for d in \
      /opt/mingw32/lib \
      /usr/i686-w64-mingw32/sys-root/mingw/lib \
      /usr/i686-w64-mingw32/lib \
      /usr/lib/i686-w64-mingw32; do
      if [ -f "$d/libmsvcrt.a" ]; then mingw=$d; break; fi
    done
  fi
  [ -n "$mingw" ] && [ -f "$mingw/libmsvcrt.a" ] || {
    echo "winprobe: 32-bit libmsvcrt.a not found (install mingw32-crt / gcc-mingw-w64-i686 or set MINGW_LIB)" >&2
    exit 1
  }
fi

cd "$build"

block_of() { awk -v key="build $1:" 'index($0, key) == 1 { on = 1; next } on && /^build / { exit } on { print }' build.ninja; }

# 1. Stage-1 already builds tu/ and include/ directly; no override recompilation needed.
echo "winprobe: 0 overrides ($arch, tu/ and include/ built directly by stage-1)"

# 2. Probe-only objects (extra/*.cpp), compiled like particle_system.cpp.
block=$(block_of "CMakeFiles/halo3_game.dir$tree/tu/blamlibxbox/particle_system.cpp.obj")
get() { printf '%s\n' "$block" | sed -n "s/^  $1 = //p"; }
extra_defines=$(get DEFINES)
extra_includes=$(get INCLUDES)
extra_flags=$(get FLAGS)
extra_defs=
if grep -qE '^(CMAKE_BUILD_TYPE:STRING=Release|HALO3_RELEASE_BUILD:BOOL=ON)$' "$build/CMakeCache.txt" 2>/dev/null; then
  extra_defs="-DHALO3_RELEASE_BUILD=1"
fi
deps_stale() {
  local obj=$1 dep=$2 f
  [ ! -f "$obj" ] || [ ! -f "$dep" ] && return 0
  while IFS= read -r f; do
    [ -n "$f" ] && { [ ! -f "$f" ] || [ "$f" -nt "$obj" ]; } && return 0
  done < <(awk '{ sub(/^[^:]*:[ \t]*/, ""); gsub(/\\$/, ""); for (i = 1; i <= NF; i++) print $i }' "$dep")
  return 1
}
logo_png=$here/h3_hd_logo.png
bungie_png=$here/bungie_hd_logo.png
bash "$script_dir/render-menu-logos.sh" "$here" "$src/extra"
compile_extra_one() {
  local unit=$1
  local name obj
  name=$(basename "$unit")
  obj=$here/obj/extra_$name.obj
  if [ ! "$obj" -nt "$unit" ] || deps_stale "$obj" "$obj.d" ||
     [ "$(cat "$obj.defs" 2>/dev/null)" != "$extra_defs $extra_flags" ] ||
     { [ "$name" = "h3_hd_logo.cpp" ] && { { [ -f "$logo_png" ] && [ "$logo_png" -nt "$obj" ]; } || { [ -f "$bungie_png" ] && [ "$bungie_png" -nt "$obj" ]; }; }; }; then
    echo "winprobe: compile extra $name"
    eval "CCACHE_DISABLE=1 clang++ --target=$target $extra_defines $extra_defs $extra_includes $extra_flags -include '$repo/port/sdk/runtime/port_abi.h' -iquote '$repo/port/sdk' --embed-dir='$here' -MMD -MF '$obj.d' -c '$unit' -o '$obj'"
    printf '%s\n' "$extra_defs $extra_flags" > "$obj.defs"
  fi
}
pids=()
: > "$out/extra.txt"
for unit in "$src"/extra/*.cpp; do
  [ -e "$unit" ] || continue
  if [ "$(basename "$unit")" = "test_hooks_noop.cpp" ] && [ -f "$src/extra/sim_scenario.cpp" ] && [ -f "$src/extra/h3_test_ipc.cpp" ]; then
    continue
  fi
  compile_extra_one "$unit" &
  pids+=($!)
  if [ "${#pids[@]}" -ge "$jobs" ]; then
    wait "${pids[0]}"
    pids=("${pids[@]:1}")
  fi
  echo "$here/obj/extra_$(basename "$unit").obj" >> "$out/extra.txt"
done
for pid in "${pids[@]}"; do
  wait "$pid"
done

# 3. Direct 0-filler, 0-stub final link with empty poison-table metadata for stub_report.c.
cat "$out/extra.txt" "$build/stage1/objects.txt" > "$out/objects.txt"
objects=$out/objects.txt
cat > "$out/no_stubs.c" <<'EOF'
#include "runtime/port_runtime.h"
const port_poisoned_datum port_poison_table[1] = { { 0, 0, 0 } };
const __SIZE_TYPE__ port_poison_count = 0;
EOF
clang --target=$target -c "$out/no_stubs.c" -I"$repo/port/sdk" -o "$out/stubs.obj"
printf 'kind\tname\n' > "$out/stubs.tsv"

dbg_flags=(/debug)
if [ "${WINPROBE_DEBUG:-1}" = 0 ]; then
  dbg_flags=(/Brepro)
fi
opt_level=2
if grep -q '^CMAKE_BUILD_TYPE:STRING=Release$' "$build/CMakeCache.txt" 2>/dev/null; then
  opt_level=3
fi
lto_flags=()
if [ -s "$build/stage1/objects.txt" ] && grep -q 'LLVM.*bitcode' < <(file -f "$build/stage1/objects.txt" 2>/dev/null); then
  lto_flags=(/opt:lldlto="$opt_level" /opt:lldltojobs="$jobs" /lldltocache:"$build/stage1/lto-cache")
fi
res_args=()
nav_lib=()
if [[ $arch == x86_64 ]]; then
  "$repo/port/probe/build-bot-nav.sh" windows "$here"
  nav_lib=("$here/h3botnav.lib")
fi
[ -n "${WINPROBE_RES:-}" ] && [ -f "$WINPROBE_RES" ] && res_args=("$WINPROBE_RES")
if [ "$arch" = x86_64 ]; then
  lld-link /nologo /machine:x64 /subsystem:console /entry:port_entry /nodefaultlib /demangle:no \
    /force:multiple "${dbg_flags[@]}" "${lto_flags[@]}" \
    /out:"$here/halo3_probe.exe" @"$objects" "$out/stubs.obj" "${res_args[@]}" "${nav_lib[@]}" /map:"$out/halo3.map" \
    "$mingw/libmsvcrt.a" "$mingw/libmingwex.a" "$mingw/libkernel32.a" > "$out/link.log" 2>&1 \
    || { tail -40 "$out/link.log"; exit 1; }
else
  lld-link /nologo /machine:x86 /subsystem:console /entry:port_entry /nodefaultlib /safeseh:no /demangle:no \
    /force:multiple /largeaddressaware "${dbg_flags[@]}" "${lto_flags[@]}" /out:"$here/halo3_probe.exe" \
    @"$objects" "$out/stubs.obj" "${res_args[@]}" "${nav_lib[@]}" /map:"$out/halo3.map" \
    "$mingw/libmsvcrt.a" "$mingw/libmingwex.a" "$mingw/libkernel32.a" > "$out/link.log" 2>&1 \
    || { tail -40 "$out/link.log"; exit 1; }
fi
echo "winprobe: $here/halo3_probe.exe ($arch, 0 fillers, 0 stubs)"
