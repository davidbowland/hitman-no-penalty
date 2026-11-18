#!/usr/bin/env bash
# Cross-builds build/NoPenalty.dll and build/NoPenalty.pdb in the hitman-no-penalty-build
# Docker image. NP_DWARF=OFF leaves the DWARF debug info (for GDB under Proton) out of the
# DLL, as CI does for releases; it defaults to ON.
set -euo pipefail
cd "$(dirname "$0")/.."

# shellcheck source=scripts/lib/docker.sh
. scripts/lib/docker.sh

# A cache from before NP_DWARF has -gdwarf baked into the RelWithDebInfo flags, which would
# override NP_DWARF; start that build dir's configuration over.
if [ -f build/CMakeCache.txt ] &&
   grep -E '^CMAKE_(C|CXX)_FLAGS_RELWITHDEBINFO[:=].*gdwarf' build/CMakeCache.txt >/dev/null; then
    echo "Removing build/CMakeCache.txt (it predates NP_DWARF)"
    rm -f build/CMakeCache.txt
fi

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
