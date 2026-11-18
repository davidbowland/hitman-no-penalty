#!/usr/bin/env bash
# Packs build/NoPenalty.dll into build/NoPenalty-<version>.zip for players: a Retail/mods
# folder to copy into the game's folder, and install steps (packaging/INSTALL.txt). The
# version is the one CMakeLists.txt sets (scripts/version.sh). Run after scripts/build.sh; needs zip.
set -euo pipefail
cd "$(dirname "$0")/.."

if [ $# -gt 0 ]; then
    echo "usage: $0 (takes no arguments; packs build/NoPenalty.dll)" >&2
    exit 1
fi
if [ ! -f build/NoPenalty.dll ]; then
    echo "build/NoPenalty.dll not found -- run scripts/build.sh first" >&2
    exit 1
fi

version="$(scripts/version.sh)"

stage="$(mktemp -d)"
trap 'rm -rf "${stage}"' EXIT
mkdir -p "${stage}/Retail/mods"
cp build/NoPenalty.dll "${stage}/Retail/mods/"
# CRLF, so Notepad on older Windows shows the lines.
sed -e "s/@VERSION@/${version}/" -e 's/$/\r/' packaging/INSTALL.txt > "${stage}/How to install NoPenalty.txt"

zip_path="build/NoPenalty-${version}.zip"
rm -f "${zip_path}"
(cd "${stage}" && zip -q -X -r - "How to install NoPenalty.txt" Retail) > "${zip_path}"
echo "Packed ${zip_path}"
