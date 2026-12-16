#!/usr/bin/env bash
# self-test.sh: builds the mod with its in-game checks (Private/SelfTest.inl) for the Linux dedicated server only, into
# out/Hypermachines, with the content of the last full build (build.sh), as its buildings and research are assets. Takes the
# shared sml-project build lock. Never ship it.
set -euo pipefail
ulimit -c 0
root=$(cd "$(dirname "$0")/.." && pwd)
p=Hypermachines
T=${TOOLCHAINS:-$HOME/development/satisfactory/.toolchains}
dest=$T/sml-project/Mods/$p
exec 9>>"$T/sml-project/.build.lock"
flock -n 9 || { echo "Waiting for the other build in sml-project..." >&2; flock 9; }
rm -rf "$dest"
cp -a "$root/$p" "$dest"
touch "$dest/Source/$p/$p.Build.cs" # or the build tool may reuse what it read last time, without HYPERMACHINES_SELFTEST
# Only a failed build is taken out again: adding or removing a mod's AccessTransformers recompiles the whole game.
trap 'rm -rf "$dest"' ERR
systemd-run --user --scope -q -p MemoryHigh=14G -p MemoryMax=16G -p MemorySwapMax=2G -p CPUWeight=20 \
    env HYPERMACHINES_SELFTEST=1 bash "$T/UnrealEngineCSS/Engine/Build/BatchFiles/Linux/Build.sh" FactoryServer Linux Shipping \
    "-Project=$T/sml-project/FactoryGame.uproject" -WaitMutex -MaxParallelActions=8
rm -rf "$root/out/$p"
mkdir -p "$root/out/$p"
cp "$dest/$p.uplugin" "$root/out/$p/"
cp -a "$dest/Binaries" "$root/out/$p/"
# Packaged mods carry BuildId "SML"; the game refuses the raw build id.
sed -i -E 's/"BuildId": "[^"]*"/"BuildId": "SML"/' "$root/out/$p/Binaries/Linux/"*.modules
content=$T/sml-project/Saved/ArchivedPlugins/$p/$p-LinuxServer.zip
unzip -qo "$content" 'Content/*' -d "$root/out/$p" || { echo "No content from a full build in $content: the checks need it" >&2; exit 1; }
