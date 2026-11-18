#!/usr/bin/env bash
# Builds and runs NoPenalty's host unit tests (np_tests) inside the hitman-no-penalty-build
# Docker image (native Linux compiler, not clang-cl), building the image if needed.
# NP_SANITIZE=address,undefined or NP_SANITIZE=thread builds them with those sanitizers, in
# build-host-asan or build-host-tsan. Extra arguments are passed to the doctest runner.
set -euo pipefail
cd "$(dirname "$0")/.."

sanitize="${NP_SANITIZE:-}"
case "${sanitize}" in
    "") build_dir=build-host ;;
    address,undefined) build_dir=build-host-asan ;;
    thread) build_dir=build-host-tsan ;;
    *)
        echo "NP_SANITIZE must be empty, address,undefined or thread (got '${sanitize}')" >&2
        exit 1
        ;;
esac

# shellcheck source=scripts/lib/docker.sh
. scripts/lib/docker.sh

# Undefined behavior fails the run instead of only printing a report.
docker_args+=(-e "UBSAN_OPTIONS=${UBSAN_OPTIONS:-halt_on_error=1:print_stacktrace=1}")

docker_run bash -c 'build="/src/$1" sanitize="$2"; shift 2
                    cmake -S /src/tests -B "${build}" -G Ninja -DCMAKE_BUILD_TYPE=Release \
                          -DNP_SANITIZE="${sanitize}" \
                    && cmake --build "${build}" \
                    && "${build}/np_tests" "$@"' np_tests "${build_dir}" "${sanitize}" "$@"
