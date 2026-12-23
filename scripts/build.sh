#!/usr/bin/env bash
# Usage: build.sh [Hypermachines]. Builds that plugin for the Windows client and the Windows and Linux
# dedicated servers, merged into one zip, with the toolchain in
# ~/development/satisfactory/.toolchains (see that repo's scripts/build-linux.sh).
set -euo pipefail
ulimit -c 0
unset HYPERMACHINES_SELFTEST # a release never holds the in-game checks (Hypermachines.Build.cs)
root=$(cd "$(dirname "$0")/.." && pwd)
plugin=${1:-Hypermachines}
T=${TOOLCHAINS:-$HOME/development/satisfactory/.toolchains}
project="$T/sml-project/FactoryGame.uproject"
engine="$T/UnrealEngineCSS"
export WINEDEBUG=-all UE_WINE_MSVC="$T/msvc"
dest="$T/sml-project/Mods/$plugin"
rm -rf "$dest"
cp -a "$root/$plugin" "$dest"
touch "$dest/Source/$plugin/$plugin.Build.cs" # or the build tool may reuse a self-test build's
bash "$engine/Engine/Build/BatchFiles/Linux/Build.sh" FactoryEditor Linux Development "-Project=$project" -WaitMutex -MaxParallelActions=8
# Generated content: start empty every build so nothing stale is cooked.
rm -rf "$dest/Content"
mkdir -p "$dest/Content"
"$engine/Engine/Binaries/Linux/UnrealEditor-Cmd" "$project" -run=pythonscript "-script=$root/scripts/make-assets.py" \
    -unattended -nosplash -nullrhi -DDC-ForceMemoryCache
# A failed machines.py would give an empty list (set -e misses a failing substitution in a for-list), so check it first.
assets=$(python3 "$root/scripts/machines.py")
[[ -n $assets ]] || { echo "machines.py listed no assets" >&2; exit 1; }
for asset in $assets; do
    [[ -f "$dest/Content/$asset.uasset" ]] || { echo "Missing generated asset: $asset" >&2; exit 1; }
done
# After the content, which starts from an empty folder.
python3 "$root/scripts/localize.py" --engine "$engine" --install "$dest"
bash "$engine/Engine/Build/BatchFiles/RunUAT.sh" "-ScriptsForProject=$project" PackagePlugin "-project=$project" \
    -DLCName=$plugin -clientconfig=Shipping -serverconfig=Shipping -utf8output -build -nocompileeditor \
    -ubtargs=-MaxParallelActions=8 -platform=Win64 -server -serverplatform=Win64+Linux -merge
# Release set, as Teleport Logistics ships it: combined zip (SMM and ficsit), one per platform, source, checksums.
version=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["SemVersion"])' "$root/$plugin/$plugin.uplugin")
archived="$T/sml-project/Saved/ArchivedPlugins/$plugin"
# Whatever the environment said: every build with the checks holds their log marker, in UTF-16 as all the game's text.
binaries=$(mktemp -d)
trap 'rm -rf "$binaries"' EXIT
unzip -qo "$archived/$plugin.zip" '*.dll' '*.so' -d "$binaries"
while IFS= read -r -d '' binary; do
    if { strings "$binary"; strings -e l "$binary"; } | grep SELFTEST >/dev/null; then
        echo "Self-test build: ${binary#"$binaries"/} holds SELFTEST. Not a release." >&2
        exit 1
    fi
done < <(find "$binaries" -type f -print0)
mkdir -p "$root/dist"
cd "$root/dist"
cp "$archived/$plugin.zip" "$plugin-$version.zip"
for platform in Windows WindowsServer LinuxServer; do
    cp "$archived/$plugin-$platform.zip" "$plugin-$version-$platform.zip"
done
git -C "$root" rev-parse -q --verify HEAD >/dev/null || { echo "No commit yet: skipping the source zip and checksums"; exit 0; }
git -C "$root" archive --format=zip --prefix="${plugin,,}-$version/" -o "$root/dist/$plugin-$version-source.zip" HEAD
sha256sum "$plugin-$version"{,-Windows,-WindowsServer,-LinuxServer,-source}.zip > SHA256SUMS
echo "Release set in $root/dist (source zip is from HEAD; tag it before releasing):"
cat SHA256SUMS
