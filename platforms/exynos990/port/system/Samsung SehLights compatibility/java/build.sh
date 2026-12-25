#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Regenerates ../smali/HyosSehFace*.smali from src/ (javac against the compile-only stubs/, d8, the baksmali of
# apktool). Run it after editing src/; compile.sh only copies the smali.
set -Eeuo pipefail
here=$(cd "$(dirname "$0")" && pwd); mod=$(dirname "$here")
ROOT=$(cd "$mod/../../../../.." && pwd)
source "$ROOT/scripts/dependencies.sh" >/dev/null
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
mapfile -d '' -t stubs < <(find "$here/stubs" -name '*.java' -print0)
mapfile -d '' -t sources < <(find "$here/src" -name '*.java' -print0)
javac --release 11 -nowarn -encoding UTF-8 -d "$tmp/stubs" "${stubs[@]}"
javac --release 11 -encoding UTF-8 -cp "$tmp/stubs" -d "$tmp/classes" "${sources[@]}"
(cd "$tmp/classes" && zip -q -r "$tmp/classes.jar" .); (cd "$tmp/stubs" && zip -q -r "$tmp/stubs.jar" .)
mkdir -p "$tmp/dex"
android-d8 --release --min-api 30 --classpath "$tmp/stubs.jar" --output "$tmp/dex" "$tmp/classes.jar"
(cd "$tmp/dex" && zip -q "$tmp/hyos.jar" classes.dex)
apktool d -q -f -o "$tmp/smali" "$tmp/hyos.jar"
rm -f "$mod"/smali/HyosSehFace*.smali
find "$tmp/smali" -name 'HyosSehFace*.smali' -exec cp -- {} "$mod/smali/" \;
ls "$mod"/smali/HyosSehFace*.smali
