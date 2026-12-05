#!/usr/bin/env bash
# Prints the version CMakeLists.txt sets (e.g. 0.9.0). With --next-minor, prints the next minor
# version (0.10.0); with --next-patch, the next patch version (0.9.1). With --set X.Y.Z, writes
# that version to CMakeLists.txt, and restores the file if the new version doesn't read back.
set -euo pipefail
cd "$(dirname "$0")/.."

usage() {
    echo "usage: $0 [--next-minor | --next-patch | --set <X.Y.Z>]" >&2
    exit 1
}

read_version() {
    sed -n 's/^project(NoPenalty VERSION \([0-9]*\.[0-9]*\.[0-9]*\) .*/\1/p' CMakeLists.txt
}

version="$(read_version)"
if [ -z "${version}" ]; then
    echo "could not read the version from CMakeLists.txt" >&2
    exit 1
fi

case "${1-}" in
    "")
        [ $# -le 1 ] || usage
        echo "${version}"
        ;;
    --next-minor)
        [ $# -eq 1 ] || usage
        IFS=. read -r major minor _ <<< "${version}"
        echo "${major}.$((minor + 1)).0"
        ;;
    --next-patch)
        [ $# -eq 1 ] || usage
        IFS=. read -r major minor patch <<< "${version}"
        echo "${major}.${minor}.$((patch + 1))"
        ;;
    --set)
        [ $# -eq 2 ] || usage
        new="$2"
        [[ "${new}" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || usage
        backup="$(mktemp)"
        trap 'rm -f "${backup}"' EXIT
        cp CMakeLists.txt "${backup}"
        # Writes through a temp file, so it behaves the same with BSD and GNU sed.
        sed "s/^project(NoPenalty VERSION [0-9.]* /project(NoPenalty VERSION ${new} /" "${backup}" > CMakeLists.txt
        if [ "$(read_version)" != "${new}" ]; then
            cp "${backup}" CMakeLists.txt
            echo "could not set the version in CMakeLists.txt to ${new}; left it unchanged" >&2
            exit 1
        fi
        ;;
    *) usage ;;
esac
