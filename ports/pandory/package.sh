#!/bin/sh
# Makes dist/flycastrophe.zip for the card from the ARM build (build.sh). No games, no BIOS files.
#   sh ports/pandory/package.sh [--sdk /opt/pandorydx] [--build DIR] [--out DIR]
set -e
TREE=$(cd "$(dirname "$0")/../.." && pwd -P)
SDK=/opt/pandorydx; BUILD=$TREE/../build/arm; OUT=$TREE/../dist
while [ $# -gt 0 ]; do case "$1" in --sdk) SDK=$2;; --build) BUILD=$2;; --out) OUT=$2;; *) echo "? $1" >&2; exit 2;; esac; shift 2; done
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd -P)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; trap 'exit 1' INT TERM HUP
G=$W/flycastrophe/pandory/flycastrophe; mkdir -p "$G" "$W/flycastrophe/roms_pandory/scripts"
cp "$BUILD/flycast" "$G/Flycastrophe"
"$SDK/existing_toolchain_gcc_6.3.1_linaro/bin/arm-linux-gnueabihf-strip" "$G/Flycastrophe"
P=$TREE/ports/pandory/dist
cp -r "$P/README.txt" "$P/licenses" "$P/data" "$P/games" "$G/"
cp "$TREE/LICENSE" "$G/LICENSE.txt"
cp "$P/flycastrophe.sh" "$W/flycastrophe/roms_pandory/scripts/"
find "$W/flycastrophe" -type d -exec chmod 755 {} +; find "$W/flycastrophe" -type f -exec chmod 644 {} +
chmod 755 "$G/Flycastrophe" "$W/flycastrophe/roms_pandory/scripts/flycastrophe.sh"
rm -f "$OUT/flycastrophe.zip"; (cd "$W" && zip -q -r -X "$OUT/flycastrophe.zip" flycastrophe)
ls -l "$OUT/flycastrophe.zip"
