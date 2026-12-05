#!/usr/bin/env bash
# Packs build/NoPenalty.dll into build/NoPenalty-<version>.zip for players: a Retail/mods
# folder to copy into the game's folder, and install steps (packaging/INSTALL.txt). Also
# writes build/manifest.json, which the mod's updater reads from its channel's release: the
# version, the oldest ZHMModSDK it runs on (the DevPkg it was built against), and the DLL's
# size and SHA-256. The version is the one CMakeLists.txt sets (scripts/version.sh). Run
# after scripts/build.sh; needs zip.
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

min_sdk="$(sed -n 's/^#define ZHMMODSDK_VER "\([0-9]*\.[0-9]*\.[0-9]*\)".*/\1/p' third_party/devpkg/include/ModSDKVersion.h)"
if [ -z "${min_sdk}" ]; then
    echo "could not read the SDK version from third_party/devpkg/include/ModSDKVersion.h" >&2
    exit 1
fi
if command -v sha256sum > /dev/null; then
    sha="$(sha256sum build/NoPenalty.dll | cut -d' ' -f1)"
else
    sha="$(shasum -a 256 build/NoPenalty.dll | cut -d' ' -f1)"
fi
size="$(wc -c < build/NoPenalty.dll | tr -d ' ')"
printf '{"version":"%s","min_sdk":"%s","sha256":"%s","size":%s}\n' \
    "${version}" "${min_sdk}" "${sha}" "${size}" > build/manifest.json
echo "Wrote build/manifest.json"
