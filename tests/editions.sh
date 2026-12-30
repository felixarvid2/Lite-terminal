#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run both launchers in the same login environment. They must share sessions
# but never forward a new window to the other engine.
set -euo pipefail

classic=${1:?path to lightterm}
blood=${2:?path to lightterm-blood}
tmp=$(mktemp -d)
export HOME=$tmp/home XDG_CONFIG_HOME=$tmp/conf XDG_STATE_HOME=$tmp/state
export XDG_RUNTIME_DIR=$tmp/run LC_ALL=C SHELL=/bin/sh
mkdir -m 700 "$HOME" "$XDG_CONFIG_HOME" "$XDG_STATE_HOME" "$XDG_RUNTIME_DIR"
unset WAYLAND_DISPLAY
cleanup() {
    "$classic" kill editions >/dev/null 2>&1 || :
    local pid
    for pid in $(jobs -p); do kill "$pid" 2>/dev/null || :; done
    wait || :
    rm -rf "$tmp"
}
trap cleanup EXIT

source "$(dirname "$0")/xvfb.sh"
lightterm_start_xvfb "${LIGHTTERM_TEST_XVFB:-Xvfb}" "$tmp" 1280x800x24
window() {
    timeout 6 xdotool search --onlyvisible --sync --class "^$1$" | head -n1
}
"$classic" --no-restore --no-session -e sleep 30 &
pid_c=$!
cwin=$(window LightTerm)
"$blood" --no-restore --no-session -e sleep 30 &
pid_b=$!
bwin=$(window LightTermBlood)
[[ $cwin != "$bwin" ]]
[[ $(xdotool getwindowpid "$cwin") == "$pid_c" ]]
[[ $(xdotool getwindowpid "$bwin") == "$pid_b" ]]
timeout 6 "$blood" --no-restore --no-session -e sleep 30
for _ in {1..60}; do
    count=$(xdotool search --onlyvisible --class '^LightTermBlood$' | wc -l)
    [[ $count == 2 ]] && break
    sleep 0.05
done
[[ $count == 2 ]]
for win in $(xdotool search --onlyvisible --class '^LightTermBlood$'); do
    [[ $(xdotool getwindowpid "$win") == "$pid_b" ]]
done
echo "Window routing OK"

# Start a named shell with one edition and read its own expansion of a
# variable through the other. Escaping the marker avoids matching PTY echo.
"$classic" attach editions -e sh -c 'export LT_EDITION=shared; exec sh'
for _ in {1..80}; do
    "$blood" sessions | grep -qw editions && break
    sleep 0.05
done
"$blood" sessions | grep -qw editions
(printf 'echo "handoff-$LT_EDITION"\n'; sleep 0.5) |
    timeout 3 "$blood" --session-bridge editions > "$tmp/output" 2>&1 || :
grep -aq 'handoff-shared' "$tmp/output"
"$blood" kill editions
echo "Cross-edition session OK"
