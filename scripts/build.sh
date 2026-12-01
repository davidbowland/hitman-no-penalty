#!/usr/bin/env bash
# Cross-builds build/NoPenalty.dll and build/NoPenalty.pdb in the hitman-no-penalty-build
# Docker image. NP_DWARF=OFF leaves the DWARF debug info (for GDB under Proton) out of the
# DLL, as CI does for releases; it defaults to ON.
set -euo pipefail
cd "$(dirname "$0")/.."

# shellcheck source=scripts/lib/docker.sh
. scripts/lib/docker.sh

# shellcheck disable=SC2016 # $1 expands in the container
docker_run bash -c 'cmake -S /src -B /src/build -G Ninja \
                         -DCMAKE_TOOLCHAIN_FILE=/src/cmake/clang-cl.cmake \
                         -DCMAKE_BUILD_TYPE=RelWithDebInfo \
                         -DNP_DWARF="$1" \
                     && cmake --build /src/build' build "${NP_DWARF:-ON}"

dll=build/NoPenalty.dll
if [ ! -f "${dll}" ]; then
    echo "Build finished but ${dll} is missing" >&2
    exit 1
fi
echo "Built $(pwd)/${dll}"
