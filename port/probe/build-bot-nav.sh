#!/usr/bin/env bash
# Compile the standard-library navmesh SDK behind a small C ABI.
set -euo pipefail
repo=$(cd "$(dirname "$0")/../.." && pwd)
target=$1
out=$2
detour=$repo/port/third_party/recastnavigation/Detour
sdk=$repo/port/sdk
sources=("$sdk/bots/navigation.cc" "$sdk/navmesh/navmesh.cpp" "$sdk/navmesh/query.cpp" "$detour"/Source/*.cpp)
flags=(-std=c++17 -O2 -DH3NAV_BUILD -I"$detour/Include" -shared)
if [[ $target == linux ]]; then
    cxx=clang++
    library="$out/libh3botnav.so"
    flags+=(-fPIC -mstackrealign -fvisibility=hidden -Wl,-Bsymbolic,--exclude-libs,ALL)
    stdcxx_path=$("$cxx" -print-file-name=libstdc++.a 2>/dev/null || true)
    if [[ -n $stdcxx_path && -f $stdcxx_path ]]; then
        libs=(-static-libgcc -static-libstdc++ "${HALO3_STATIC_ZLIB_LINUX:--lz}")
    else
        libs=("${HALO3_STATIC_ZLIB_LINUX:--lz}")
    fi
else
    cxx=x86_64-w64-mingw32-g++-posix
    library="$out/h3botnav.dll"
    mkdir -p "$out/nav-include"
    cp /usr/include/{zconf,zlib}.h "$out/nav-include/"
    flags+=(-I"$out/nav-include" "-Wl,--out-implib,$out/h3botnav.lib")
    libs=(-static "${HALO3_STATIC_ZLIB_WIN64:--lz}")
fi
if [[ -f $library && ( $target == linux || -f $out/h3botnav.lib ) ]] &&
   [[ -z $(find "$sdk/bots/navigation.h" "$sdk/bots/navigation.cc" "$sdk/navmesh" "$detour" "$0" -type f -newer "$library" -print -quit) ]]; then
    exit 0
fi
"$cxx" "${flags[@]}" "${sources[@]}" "${libs[@]}" -o "$library"
