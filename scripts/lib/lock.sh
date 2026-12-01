# shellcheck shell=bash
# The machine-wide lock that makes Docker builds from several checkouts or worktrees take
# turns (several at once can run the Docker VM out of memory). Sourced by locked.sh and
# docker.sh.
#
# The lock is a symlink whose target is the owner's PID, so taking it and recording the
# owner are one atomic step; a lock whose owner has exited is broken.

# Waits for the lock, takes it for this shell and releases it when the shell exits. Sets the
# shell's EXIT trap. Does nothing when an ancestor already holds it (HITMAN_MOD_LOCK_HELD is
# exported to everything run while it is held), so scripts run under locked.sh don't wait on
# their own lock.
take_docker_lock() {
    if [ -n "${HITMAN_MOD_LOCK_HELD:-}" ]; then
        return 0
    fi
    local lock="${TMPDIR:-/tmp}/hitman-mod-docker.lock"
    local waiting=0 holder
    while :; do
        # Older versions of locked.sh used a directory here.
        if [ -d "${lock}" ] && [ ! -L "${lock}" ]; then
            echo "${lock} is a lock directory left by an older locked.sh;" \
                 "if no build is running, remove it (rm -r \"${lock}\") and retry" >&2
            exit 1
        fi
        if ln -s "$$" "${lock}" 2>/dev/null; then
            break
        fi
        holder="$(readlink "${lock}" 2>/dev/null || true)"
        if [ -z "${holder}" ]; then
            continue # released between ln and readlink
        fi
        if ! ps -p "${holder}" >/dev/null 2>&1; then
            # Re-check just before removing, so a lock another waiter already broke and
            # re-took isn't removed too.
            if [ "$(readlink "${lock}" 2>/dev/null || true)" = "${holder}" ]; then
                echo "Breaking stale lock held by PID ${holder}" >&2
                rm -f "${lock}"
            fi
            continue
        fi
        if [ "${waiting}" -eq 0 ]; then
            echo "waiting for lock held by PID ${holder}" >&2
            waiting=1
        fi
        sleep 5
    done
    # shellcheck disable=SC2064 # expand ${lock} now; it's local to this function
    trap "rm -f $(printf '%q' "${lock}")" EXIT
    export HITMAN_MOD_LOCK_HELD="$$"
}
