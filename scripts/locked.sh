#!/usr/bin/env bash
# Runs a command while holding the machine-wide Docker build lock (scripts/lib/lock.sh).
# build.sh, test.sh and format.sh take the lock themselves; use this to hold it across
# several of them, e.g. scripts/locked.sh bash -c 'scripts/format.sh && scripts/build.sh'.
set -euo pipefail

# shellcheck source=scripts/lib/lock.sh
. "$(dirname "$0")/lib/lock.sh"
take_docker_lock
"$@"
