#!/usr/bin/env bash
# Smoke test för Wayland-versionen med den falska kompositorn build/wl_harness.
# Kräver: make wayland build/wl_harness (och en fungerande xkb-databas).
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
APP=${BIN:-$ROOT/build/lightterm-wayland}
HARNESS=${HARNESS:-$ROOT/build/wl_harness}

if [ ! -x "$APP" ]; then
    echo "saknar $APP (kör make wayland)" >&2
    exit 1
fi
if [ ! -x "$HARNESS" ]; then
    echo "saknar $HARNESS (kör make build/wl_harness)" >&2
    exit 1
fi

WORK=$(mktemp -d "${TMPDIR:-/tmp}/lt-wl-smoke.XXXXXX") || exit 1
cleanup() {
    if [ -n "${SMOKE_OUT:-}" ] && [ -d "$SMOKE_OUT" ]; then
        cp -f "$WORK"/*.png "$WORK"/*.log "$WORK"/*.exit "$SMOKE_OUT"/ 2>/dev/null || true
    fi
    rm -rf "$WORK"
}
trap cleanup EXIT

export XDG_RUNTIME_DIR=$WORK/run
mkdir -m 700 "$XDG_RUNTIME_DIR"
export HOME=$WORK/home XDG_CONFIG_HOME=$WORK/cfg
mkdir -p "$HOME" "$XDG_CONFIG_HOME"

FAILS=0
fail() {
    echo "FAIL: $*" >&2
    FAILS=$((FAILS + 1))
}

H_PID=""
APP_PID=""
CASE=""
SOCK=""

start_case() {
    CASE=$1
    DELAY=$2
    shift 2
    SOCK="wl-$CASE-$$"
    coproc H { "$HARNESS" "$SOCK"; }
    H_PID=$H_PID
    local ready=""
    read -r -t 5 ready <&${H[0]} || true
    if [ "$ready" != "READY $SOCK" ]; then
        fail "$CASE: harness startade inte (fick: $ready)"
        return 1
    fi
    (
        WAYLAND_DISPLAY=$SOCK \
        LIGHTTERM_WL_DUMP=$WORK/$CASE.png \
        LIGHTTERM_WL_DUMP_DELAY_MS=$DELAY \
        LIGHTTERM_WL_DUMP_EXIT=1 \
        timeout 20 "$APP" "$@" >"$WORK/$CASE.log" 2>&1
        echo $? >"$WORK/$CASE.exit"
    ) &
    APP_PID=$!
}

send() {
    printf '%s\n' "$@" >&${H[1]} 2>/dev/null || true
}

finish_case() {
    wait "$APP_PID" 2>/dev/null || true
    local rc=""
    [ -f "$WORK/$CASE.exit" ] && rc=$(cat "$WORK/$CASE.exit")
    if [ "$rc" != "0" ]; then
        fail "$CASE: app avslutade med $rc"
        sed 's/^/  app: /' "$WORK/$CASE.log" 2>/dev/null | head -5 >&2
    elif [ ! -s "$WORK/$CASE.png" ]; then
        fail "$CASE: ingen skärmdump"
    else
        echo "ok: $CASE"
    fi
    send quit
    wait "$H_PID" 2>/dev/null || true
}

# 1. Grundläggande: skriv i skalet.
start_case basic 2200 -e sh
sleep 1.0
send 'type echo hej' 'key 28 1 0' 'key 28 0 0'
sleep 0.3
send title
TITLE=""
read -r -t 3 TITLE <&${H[0]} || true
case "$TITLE" in
title:*) ;;
*) fail "basic: oväntad titel '$TITLE'" ;;
esac
finish_case

# 2. Dela fönstret och skriv i båda rutorna.
start_case split 2800 -e sh
sleep 1.0
send 'type echo AAA' 'key 28 1 0' 'key 28 0 0'
sleep 0.2
send 'combo 5 19'
sleep 0.3
send 'type echo BBB' 'key 28 1 0' 'key 28 0 0'
sleep 0.2
finish_case

# 3. Ny flik och sökfält.
start_case tabs 2800 -e sh
sleep 1.0
send 'type echo TAB1' 'key 28 1 0' 'key 28 0 0'
sleep 0.2
send 'combo 5 20'
sleep 0.3
send 'type echo TAB2' 'key 28 1 0' 'key 28 0 0'
sleep 0.2
send 'combo 5 33'
sleep 0.2
send 'type TAB2' 'key 28 1 0' 'key 28 0 0'
sleep 0.2
finish_case

# 4. Genvägsöversikt (F1) och inställningar (Ctrl+,).
start_case overlay 1800 -e sh
sleep 1.0
send 'key 59 1 0' 'key 59 0 0'
finish_case

start_case prefs 1800 -e sh
sleep 1.0
send 'combo 4 51'
finish_case

# 5. Meny och högerklicksmeny.
start_case menu 1800 -e sh
sleep 1.0
send 'click 1 782 17'
finish_case

start_case ctxmenu 1800 -e sh
sleep 1.0
send 'click 3 200 200'
finish_case

# 6. Urklipp: klistra in från värden, kopiera med Ctrl+Shift+A/C.
start_case clip 3000 -e sh
sleep 1.0
send 'clip hello-from-host'
CLIPLINE=""
read -r -t 3 CLIPLINE <&${H[0]} || true
if [ "$CLIPLINE" != "clip-ready" ]; then
    fail "clip: klistra-in-beredskap uteblev ('$CLIPLINE')"
fi
sleep 0.2
send 'combo 5 47'
sleep 0.3
send 'combo 5 30' 'combo 5 46'
sleep 0.4
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:*hello-from-host*) ;;
*) fail "clip: kopierad text saknar 'hello-from-host' ('$GOT')" ;;
esac
finish_case

# 7. Flerradig inklistring ger bekräftelsedialog.
start_case pasteconfirm 2600 -e sh
sleep 1.0
send 'clip rad1\nrad2'
CLIPLINE=""
read -r -t 3 CLIPLINE <&${H[0]} || true
sleep 0.2
send 'combo 5 47'
finish_case

# 8. Omskalning (större yta).
start_case resize 2400 -e sh
sleep 1.0
send 'type echo SIZE' 'key 28 1 0' 'key 28 0 0'
sleep 0.2
send 'resize 1100 700'
finish_case

# 9. Markera med musen, kopiera och läs tillbaka ur urklippet.
start_case select 2600 -e sh
sleep 1.0
send 'type echo MARKER123' 'key 28 1 0' 'key 28 0 0'
sleep 0.4
send 'move 20 68' 'press 1 20 68' 'move 60 68' 'move 110 68' 'release 1 110 68'
sleep 0.3
send 'combo 5 46'
sleep 0.4
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:*ARKER*) ;;
*) fail "select: kopierad markering saknar 'ARKER' ('$GOT')" ;;
esac
finish_case

# 10. Dra i delningslinjen.
start_case divdrag 2400 -e sh
sleep 1.0
send 'combo 5 19'
sleep 0.3
send 'move 450 250' 'press 1 450 250' 'move 420 250' 'move 370 250' 'release 1 370 250'
finish_case

# 11. Nytt fönster i samma process.
start_case newwin 2400 -e sh
sleep 1.0
send 'combo 5 49'
sleep 0.8
send title
TITLE=""
read -r -t 3 TITLE <&${H[0]} || true
case "$TITLE" in
title:*) ;;
*) fail "newwin: oväntad titel '$TITLE'" ;;
esac
finish_case

if [ "$FAILS" -gt 0 ]; then
    echo "$FAILS fel" >&2
    exit 1
fi
echo "Alla Wayland-röktester gick igenom."
