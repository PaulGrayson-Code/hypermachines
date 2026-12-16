#!/usr/bin/env bash
# build-test.sh [Plugin]: builds a research plugin for the Linux dedicated server only, into research/out/<Plugin>.
# Takes the shared sml-project build lock and removes the plugin from Mods/ afterwards, so other builds never see it.
set -euo pipefail
ulimit -c 0
root=$(cd "$(dirname "$0")" && pwd)
p=${1:-MachineSpeedTest}
T=${TOOLCHAINS:-$HOME/development/satisfactory/.toolchains}
dest=$T/sml-project/Mods/$p
exec 9>>"$T/sml-project/.build.lock"
flock -n 9 || { echo "Waiting for the other build in sml-project..." >&2; flock 9; }
rm -rf "$dest"
cp -a "$root/$p" "$dest"
trap 'rm -rf "$dest"' EXIT
systemd-run --user --scope -q -p MemoryHigh=14G -p MemoryMax=16G -p MemorySwapMax=2G -p CPUWeight=20 \
    bash "$T/UnrealEngineCSS/Engine/Build/BatchFiles/Linux/Build.sh" FactoryServer Linux Shipping \
    "-Project=$T/sml-project/FactoryGame.uproject" -WaitMutex -MaxParallelActions=8
out=$root/out/$p
rm -rf "$out"
mkdir -p "$out"
cp "$dest/$p.uplugin" "$out/"
cp -a "$dest/Binaries" "$out/"
# Packaged mods carry BuildId "SML"; the game refuses the raw build id.
sed -i -E 's/"BuildId": "[^"]*"/"BuildId": "SML"/' "$out/Binaries/Linux/"*.modules
ls -la "$out/Binaries/Linux"
