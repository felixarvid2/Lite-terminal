#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Xvfb chooses an unused display and signals readiness through fd 3. Keep
# the server alive between short xdotool probes and instrumented clients.
lightterm_start_xvfb() {
    local server=$1 work=$2 geometry=$3 number
    local -a options
    read -r -a options <<< "${LIGHTTERM_TEST_XVFB_OPTS:-}"
    "$server" -displayfd 3 -screen 0 "$geometry" -noreset -nolisten tcp "${options[@]}" \
        3>"$work/display" >"$work/xvfb.log" 2>&1 &
    XPID=$!
    for _ in {1..100}; do
        if [[ -s $work/display ]] && read -r number < "$work/display" && [[ $number =~ ^[0-9]+$ ]]; then
            export DISPLAY=:$number
            return 0
        fi
        kill -0 "$XPID" 2>/dev/null || break
        sleep 0.05
    done
    cat "$work/xvfb.log" >&2
    kill "$XPID" 2>/dev/null || :
    return 1
}
