#!/usr/bin/env bash
# Build a single arm64 APK using only the JDK and Android SDK build tools.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
export TMPDIR="${TMPDIR:-$root/tmp/work/compiler-temp}"
mkdir -p "$TMPDIR"
release=${HALO3_ANDROID_RELEASE:-0}
if [[ ${1:-} == --release ]]; then release=1; shift; fi
if [[ $# != 3 || ! $release =~ ^[01]$ ]]; then
  echo "Usage: $0 [--release] BUILD_DIR MIN_API LLVM_STRIP (HALO3_ANDROID_RELEASE=0 or 1)" >&2
  exit 2
fi
build=$(cd "$1" && pwd)
minimum_api=$2
strip=$3
sdk=${ANDROID_HOME:?Set ANDROID_HOME to your Android SDK}
jdk=${JAVA_HOME:?Set JAVA_HOME to a JDK}
export PATH="$jdk/bin:$PATH"
tools=$sdk/build-tools/${HALO3_ANDROID_BUILD_TOOLS:-35.0.0}
target_api=${HALO3_ANDROID_TARGET_API:-35}
platform=$sdk/platforms/android-$target_api/android.jar
out=$build/apk
mkdir -p "$out"
stage=$(mktemp -d "$out/package.XXXXXXXX")
trap 'find "$stage" -depth -delete' EXIT
mkdir -p "$stage"/{assets,classes,dex,lib/arm64-v8a}
version=${HALO3_VERSION:-}
if [[ -z $version && -s $root/VERSION ]]; then version=$(tr -d '\r\n' < "$root/VERSION"); fi
if [[ -z $version ]]; then
  version=$(git -C "$root" describe --tags --match 'v[0-9]*.[0-9]*.[0-9]*' --match '[0-9]*.[0-9]*.[0-9]*' --exclude '*-*') ||
    { echo "Set HALO3_VERSION or provide a VERSION file or a reachable release tag." >&2; exit 1; }
fi
if [[ ! $version =~ ^v?[0-9]+\.[0-9]+\.[0-9]+(\.[0-9]+)?(-(alpha|beta|rc)(\.[0-9]+)*)?(-[0-9]+-g[0-9a-fA-F]+)?$ ]]; then
  echo "Invalid Android release version: $version (expected vMAJOR.MINOR.PATCH[.HOTFIX][-(alpha|beta|rc).N] or git describe)" >&2
  exit 1
fi
code=${HALO3_ANDROID_VERSION_CODE:-}
if [[ -z $code ]]; then
  if [[ $(git -C "$root" rev-parse --is-shallow-repository 2>/dev/null) != false ]]; then
    echo "Set HALO3_ANDROID_VERSION_CODE or build with full Git history." >&2
    exit 1
  fi
  code=$(git -C "$root" rev-list --count HEAD)
fi
if [[ ! $code =~ ^[1-9][0-9]{0,9}$ ]] || (( code > 2100000000 )); then
  echo "Android version code must be an integer from 1 to 2100000000." >&2
  exit 1
fi
debug=()
if (( release )); then
  apk=Halo3-Android-arm64.apk
  for var in HALO3_ANDROID_KEYSTORE HALO3_ANDROID_KEYSTORE_PASS HALO3_ANDROID_KEY_ALIAS HALO3_ANDROID_KEY_PASS; do
    if [[ -z ${!var:-} ]]; then echo "Release signing requires $var." >&2; exit 1; fi
  done
  if [[ $HALO3_ANDROID_KEYSTORE -ef $out/debug.keystore || $HALO3_ANDROID_KEY_ALIAS == androiddebugkey ]]; then
    echo "Release signing requires a dedicated release key." >&2
    exit 1
  fi
  signing=(--ks "$HALO3_ANDROID_KEYSTORE" --ks-key-alias "$HALO3_ANDROID_KEY_ALIAS"
           --ks-pass env:HALO3_ANDROID_KEYSTORE_PASS --key-pass env:HALO3_ANDROID_KEY_PASS)
else
  apk=halo3-debug.apk
  key=$out/debug.keystore
  debug+=(--debug-mode)
  if [[ ! -f $key ]]; then
    "$jdk/bin/keytool" -genkeypair -keystore "$key" -storepass android -keypass android \
      -alias androiddebugkey -dname "CN=Android Debug" -keyalg RSA -keysize 2048 -validity 10000
  fi
  signing=(--ks "$key" --ks-pass pass:android --ks-key-alias androiddebugkey)
fi

cp "$here/assets/pipeline_keys.bin" "$here"/assets/pipeline_keys.v2.*.bin "$here"/assets/menu_pipeline_keys.*.bin "$stage/assets/"
for seed in "$stage"/assets/pipeline_keys*.bin; do
  [[ -s $seed ]] || { echo "Empty pipeline seed: $seed" >&2; exit 1; }
done
pack=${HALO3_ANDROID_PERFORMANCE_PACK-"$root/tmp/work/performance-shaders/halo3_shaders_performance.pack"}
if [[ -n $pack && -s $pack ]]; then
  cp "$pack" "$stage/assets/halo3_shaders_performance.pack"
  if (( release )); then
    pack=$stage/assets/halo3_shaders_performance.pack
    # The source renderer selects its seed by the v2 header's little-endian table CRC.
    read -r magic format header_size file_size < <(od -An --endian=little -tu4 -N16 "$pack")
    crc=$(od -An --endian=little -tx4 -j60 -N4 "$pack" | tr -d ' ')
    if [[ $magic != $((0x50533348)) || $format != 2 || $header_size != 96 ||
          $file_size != "$(wc -c < "$pack")" || ! -s "$stage/assets/pipeline_keys.v2.$crc.bin" ]]; then
      echo "Release requires a complete v2 Performance pack and its matching pipeline seed." >&2
      exit 1
    fi
  fi
  (cd "$stage/assets" && sha256sum halo3_shaders_performance.pack > performance.sha256)
elif (( release )) || [[ -n ${HALO3_ANDROID_PERFORMANCE_PACK:-} ]]; then
  echo "Required Performance shader pack is missing or empty: $pack" >&2
  exit 1
else
  echo "Building without a bundled shader pack. Setup can import or download one."
fi
# An Original companion enables the in-game switch on an existing Performance installation.
original=${HALO3_ANDROID_ORIGINAL_PACK-"$build/halo3_shaders_xenos.pack"}
if [[ -n $original && -s $original ]]; then
  read -r magic format header_size file_size < <(od -An --endian=little -tu4 -N16 "$original")
  if [[ $magic != $((0x50533348)) || $format != 3 || $file_size != "$(wc -c < "$original")" ]]; then
    echo "Invalid Original shader pack: $original" >&2; exit 1
  fi
  cp "$original" "$stage/assets/halo3_shaders_xenos.pack"
  (cd "$stage/assets" && sha256sum halo3_shaders_xenos.pack > original.sha256)
elif [[ -n ${HALO3_ANDROID_ORIGINAL_PACK:-} ]]; then
  echo "Requested Original shader pack is missing: $original" >&2; exit 1
fi
printf '%s\n' "${HALO3_UPDATE_URL:-https://api.github.com/repos/summers-aaron/halo-3/releases?per_page=20}" > "$stage/assets/update-url.txt"
hd_icons_dir=${HALO3_HD_MAP_ICONS_DIR-"$root/play/userdata/hd_map_icons"}
if [[ -n $hd_icons_dir && -d $hd_icons_dir ]]; then
  python3 "$root/port/packaging/encode_hd_map_icons.py" "$hd_icons_dir" "$stage/assets/hd_map_icons_webp"
  if [[ -s "$stage/assets/hd_map_icons_webp/hd_map_icons.sha256" ]]; then
    mv "$stage/assets/hd_map_icons_webp/hd_map_icons.sha256" "$stage/assets/hd_map_icons.sha256"
  fi
fi
nav_dir=${HALO3_NAVMESH_DIR-"$root/tmp/mp_bots/navmeshes"}
nav_count=0
if [[ -n $nav_dir && -d $nav_dir ]]; then
  mkdir -p "$stage/assets/navmeshes"
  for nav in "$nav_dir"/*.nav; do
    [[ -f $nav ]] || continue
    cp "$nav" "$stage/assets/navmeshes/"
    nav_count=$((nav_count + 1))
  done
  if (( nav_count > 0 )); then
    (cd "$stage/assets/navmeshes" && LC_ALL=C ls -1 *.nav | xargs sha256sum | sha256sum | awk '{print $1}' > "$stage/assets/navmeshes.sha256")
  else
    rmdir "$stage/assets/navmeshes"
  fi
fi
if (( nav_count == 0 )) && { (( release )) || [[ -n ${HALO3_NAVMESH_DIR:-} ]]; }; then
  echo "Required bot navmeshes (*.nav) are missing in: $nav_dir" >&2
  exit 1
fi

# libadrenotools hook libraries (port/build/CMakeLists.txt): the launcher copies them out of the APK into app storage
# for a user-selected Vulkan driver, since native libraries stay inside the APK (extractNativeLibs="false").
mkdir -p "$stage/assets/adrenotools/hooks"
for hook in hook_impl main_hook file_redirect_hook gsl_alloc_hook; do
  "$strip" --strip-unneeded -o "$stage/assets/adrenotools/hooks/lib$hook.so" "$build/lib$hook.so"
done
(cd "$stage/assets/adrenotools/hooks" && LC_ALL=C ls -1 *.so | xargs sha256sum | sha256sum | awk '{print $1}' > ../hooks.sha256)

"$tools/aapt2" compile --dir "$here/res" -o "$stage/resources.zip"
"$tools/aapt2" link --manifest "$here/AndroidManifest.xml" --java "$stage/generated" \
  "${debug[@]}" --version-name "$version" --version-code "$code" --min-sdk-version "$minimum_api" \
  --target-sdk-version "$target_api" -I "$platform" -A "$stage/assets" -0 pack -0 webp -0 nav \
  -o "$stage/unsigned.apk" "$stage/resources.zip"
sources=("$here"/src/io/github/summers_aaron/halo3/*.java "$stage"/generated/io/github/summers_aaron/halo3/R.java)
"$jdk/bin/javac" -J-Djava.io.tmpdir="$TMPDIR" --release 8 -encoding UTF-8 -Xlint:all -Werror \
  -classpath "$platform" -d "$stage/classes" "${sources[@]}"
"$jdk/bin/jar" -J-Djava.io.tmpdir="$TMPDIR" cf "$stage/classes.jar" -C "$stage/classes" .
"$tools/d8" -JDjava.io.tmpdir="$TMPDIR" --release --lib "$platform" --min-api "$minimum_api" \
  --output "$stage/dex" "$stage/classes.jar"
"$strip" --strip-unneeded -o "$stage/lib/arm64-v8a/libhalo3.so" "$build/libhalo3.so"
"$strip" --strip-unneeded -o "$stage/lib/arm64-v8a/libhalo3_settings.so" "$build/libhalo3_settings.so"
(cd "$stage/dex" && zip -q ../unsigned.apk classes.dex)
(cd "$stage" && zip -q -0 unsigned.apk lib/arm64-v8a/libhalo3{,_settings}.so)
"$tools/zipalign" -f -P 16 4 "$stage/unsigned.apk" "$stage/aligned.apk"
"$tools/apksigner" sign "${signing[@]}" --v4-signing-enabled false --out "$stage/signed.apk" "$stage/aligned.apk"
"$tools/apksigner" verify "$stage/signed.apk"
"$tools/zipalign" -c -P 16 4 "$stage/signed.apk"
debuggable=true
if (( release )); then debuggable=false; fi
"$tools/aapt2" dump xmltree --file AndroidManifest.xml "$stage/signed.apk" > "$stage/manifest.txt"
grep -Eq "android:debuggable\([^)]*\)=$debuggable$" "$stage/manifest.txt"
for asset in "$stage"/assets/*; do
  [[ -f $asset ]] || continue
  unzip -p "$stage/signed.apk" "assets/$(basename "$asset")" | cmp - "$asset"
done
if [[ -d "$stage/assets/hd_map_icons_webp" ]]; then
  for asset in "$stage"/assets/hd_map_icons_webp/*.webp; do
    [[ -f $asset ]] || continue
    unzip -p "$stage/signed.apk" "assets/hd_map_icons_webp/$(basename "$asset")" | cmp - "$asset"
  done
fi
if [[ -d "$stage/assets/navmeshes" ]]; then
  for asset in "$stage"/assets/navmeshes/*.nav; do
    [[ -f $asset ]] || continue
    unzip -p "$stage/signed.apk" "assets/navmeshes/$(basename "$asset")" | cmp - "$asset"
  done
fi
mv "$stage/signed.apk" "$stage/$apk"
if (( release )); then
  (cd "$stage" && sha256sum "$apk" > "$apk.sha256")
fi
rm -f "$build/$apk.idsig"
mv -f "$stage/$apk" "$build/$apk"
if (( release )); then mv -f "$stage/$apk.sha256" "$build/$apk.sha256"; fi
echo "$build/$apk"
