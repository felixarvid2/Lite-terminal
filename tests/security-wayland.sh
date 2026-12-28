#!/usr/bin/env bash
# Säkerhetstester för Wayland-versionen med den falska kompositorn.
# Prövar att OSC 52 är avstängt som standard, att inställningen öppnar det,
# att hyperlänkar skickas till xdg-open som ett enda argument (utan skal)
# och att en fientlig sessionsfil inte kan krascha appen.
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
APP=${BIN:-$ROOT/build/lightterm-wayland}
HARNESS=${HARNESS:-$ROOT/build/wl_harness}

if [ ! -x "$APP" ]; then
    echo "saknar $APP (kör make wayland)" >&2
    exit 1
fi
if [ ! -x "$HARNESS" ]; then
    echo "saknar $HARNESS (kör make wl-harness)" >&2
    exit 1
fi

WORK=$(mktemp -d "${TMPDIR:-/tmp}/lt-wl-sec.XXXXXX") || exit 1
cleanup() {
    for p in $(jobs -p); do kill "$p" 2>/dev/null; done
    wait 2>/dev/null
    rm -rf "$WORK"
}
trap cleanup EXIT

export XDG_RUNTIME_DIR=$WORK/run
mkdir -m 700 "$XDG_RUNTIME_DIR"
export HOME=$WORK/home
mkdir -p "$HOME"

FAILS=0
fail() { echo "FAIL: $*" >&2; FAILS=$((FAILS + 1)); }
ok() { echo "ok: $*"; }

H_PID=""
APP_PID=""
NAME=""

start_app() {
    NAME=$1
    CFG=$2
    shift 2
    export XDG_CONFIG_HOME=$WORK/cfg-$NAME
    mkdir -p "$XDG_CONFIG_HOME/lightterm"
    if [ -n "$CFG" ]; then
        printf '%s\n' "$CFG" >"$XDG_CONFIG_HOME/lightterm/lightterm.ini"
    fi
    SOCK="wl-sec-$NAME-$$"
    coproc H { "$HARNESS" "$SOCK"; }
    H_PID=$H_PID
    local ready=""
    read -r -t 5 ready <&${H[0]} || true
    if [ "$ready" != "READY $SOCK" ]; then
        fail "$NAME: harness startade inte (fick: $ready)"
        return 1
    fi
    (
        WAYLAND_DISPLAY=$SOCK \
        LIGHTTERM_WL_DUMP=$WORK/$NAME.png \
        LIGHTTERM_WL_DUMP_DELAY_MS=${DUMP_MS:-4000} \
        LIGHTTERM_WL_DUMP_EXIT=1 \
        timeout 14 "$APP" "$@" >"$WORK/$NAME.log" 2>&1
        echo $? >"$WORK/$NAME.exit"
    ) &
    APP_PID=$!
    sleep 0.8
}

send() { printf '%s\n' "$@" >&${H[1]} 2>/dev/null || true; }

finish_app() {
    wait "$APP_PID" 2>/dev/null || true
    local rc=""
    [ -f "$WORK/$NAME.exit" ] && rc=$(cat "$WORK/$NAME.exit")
    if [ "$rc" != "0" ]; then
        fail "$NAME: app avslutade med $rc"
        sed 's/^/  app: /' "$WORK/$NAME.log" 2>/dev/null | head -5 >&2
    fi
    send quit
    wait "$H_PID" 2>/dev/null || true
}

# Ett litet program som ber om att få sätta urklippet via OSC 52.
cat >"$WORK/osc52.sh" <<'EOF'
#!/bin/sh
printf '\033]52;c;UFdORUQ=\007'
sleep 6
EOF
chmod +x "$WORK/osc52.sh"

# 1. OSC 52 ska vara avstängt som standard.
start_app osc52-off "" --no-restore -e "$WORK/osc52.sh" || exit 1
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:none|clip:)
    ok "OSC 52 avstängt som standard"
    ;;
clip:*PWNED*)
    fail "OSC 52 ändrade urklipp utan tillstånd ($GOT)"
    ;;
*)
    fail "oväntat svar för OSC 52 avstängt ($GOT)"
    ;;
esac
finish_app

# 2. Med allow_osc52=true ska förfrågan gå igenom.
DUMP_MS=4000 start_app osc52-on $'[behavior]\nallow_osc52=true' --no-restore -e "$WORK/osc52.sh" || exit 1
GOT=""
for _ in $(seq 1 20); do
    send getclip
    read -r -t 2 GOT <&${H[0]} || true
    case "$GOT" in clip:*PWNED*) break ;; esac
    sleep 0.1
done
case "$GOT" in
clip:*PWNED*)
    ok "OSC 52 fungerar med allow_osc52=true"
    ;;
*)
    fail "OSC 52 ändrade inte urklipp med allow_osc52=true ($GOT)"
    ;;
esac
finish_app

# 3. En hyperlänk med skalkod ska gå till xdg-open som ett enda argument.
mkdir -p "$WORK/bin"
cat >"$WORK/bin/xdg-open" <<'EOF'
#!/bin/sh
printf '%s\n' "$@" >"$XDG_OPEN_LOG"
EOF
chmod +x "$WORK/bin/xdg-open"
export XDG_OPEN_LOG=$WORK/open.log
export PATH=$WORK/bin:$PATH

cat >"$WORK/link.sh" <<'EOF'
#!/bin/sh
printf '\033]8;;%s\033\\link\033]8;;\033\\\n' "$1"
sleep 6
EOF
chmod +x "$WORK/link.sh"

URL='https://example.com/$(touch '"$WORK"'/pwned);touch '"$WORK"'/pwned2'
start_app link "" --no-restore -e "$WORK/link.sh" "$URL" || exit 1
sleep 0.4
send 'combo 5 22' 'key 30 1 0' 'key 30 0 0'
for _ in $(seq 1 20); do
    [ -s "$XDG_OPEN_LOG" ] && break
    sleep 0.1
done
if [ -s "$XDG_OPEN_LOG" ]; then
    GOTURL=$(cat "$XDG_OPEN_LOG")
    if [ "$GOTURL" = "$URL" ]; then
        ok "xdg-open fick länken som ett argument"
    else
        fail "fel argument till xdg-open: $GOTURL"
    fi
else
    fail "xdg-open anropades inte"
fi
if [ -e "$WORK/pwned" ] || [ -e "$WORK/pwned2" ]; then
    fail "skalkod i länken kördes"
else
    ok "ingen skalkod i länken kördes"
fi
finish_app

# 4. En fientlig sessionsfil med djup nästning får inte krascha appen.
mkdir -p "$WORK/cfg-session/lightterm"
{
    echo "lightterm-session 1"
    echo "W 900 600 0"
    echo "T 0"
    for _ in $(seq 1 5000); do echo "S 0 0.5"; done
} >"$WORK/cfg-session/lightterm/session"
DUMP_MS=1500 start_app session "" || exit 1
finish_app

if [ "$FAILS" -ne 0 ]; then
    echo "Säkerhetstesterna för Wayland misslyckades ($FAILS fel)." >&2
    exit 1
fi
echo "Alla Wayland-säkerhetstester gick igenom."
