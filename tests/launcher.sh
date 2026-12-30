#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Startprogrammet installeras även som lightterm-wayland. Utan Wayland-bakände
# ska det falla tillbaka till X11 och aldrig köra sig självt i en evig loop.
set -euo pipefail

launcher=${1:?sökväg till lightterm}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fail() { echo "FAIL: launcher: $*" >&2; exit 1; }

stub() {
    printf '#!/bin/sh\necho %s "$@"\n' "$1" > "$work/$2"
    chmod +x "$work/$2"
}
# run VÄNTAD_KOD VÄNTAD_UTDATA PROGRAM ARGUMENT...
run() {
    local code=$1 want=$2 got status=0
    shift 2
    got=$(timeout 5 "$work/$1" "${@:2}" 2>/dev/null) || status=$?
    [[ $status == "$code" ]] || fail "$*: kod $status, väntade $code"
    [[ $got == "$want" ]] || fail "$*: '$got', väntade '$want'"
}

# Som efter "make install": två kopior av startprogrammet och X11-bakänden.
install -m755 "$launcher" "$work/lightterm"
install -m755 "$launcher" "$work/lightterm-wayland"
stub x11 lightterm-x11
export WAYLAND_DISPLAY=wayland-test
run 0 'x11 -d /a' lightterm -d /a
run 127 '' lightterm --backend=wayland
run 127 '' lightterm-wayland
# Samma fil i stället för en kopia, och en kopia från en annan version.
ln -f "$work/lightterm" "$work/lightterm-wayland"
run 0 x11 lightterm
rm "$work/lightterm-wayland"
{ cat "$launcher"; echo; } > "$work/lightterm-wayland"
chmod +x "$work/lightterm-wayland"
run 0 x11 lightterm
rm "$work/lightterm-wayland"

# I byggkatalogen är lightterm-wayland den riktiga bakänden.
stub wayland lightterm-wayland
run 0 'wayland -d /a' lightterm -d /a
run 0 x11 lightterm --backend=x11
# Som efter "make install-wayland".
install -m755 "$launcher" "$work/lightterm-wayland"
stub backend lightterm-backend-wayland
run 0 backend lightterm
run 0 backend lightterm-wayland
unset WAYLAND_DISPLAY
run 0 x11 lightterm
run 0 backend lightterm --backend wayland
echo "launcher: alla kontroller godkända"
