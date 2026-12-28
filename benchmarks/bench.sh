#!/usr/bin/env bash
# Prestandamätning för LightTerm under Xvfb.
# Mäter minne (RSS/PSS) och tidsåtgång för typiska arbetsbelastningar.
# Användning: benchmarks/bench.sh [binär]
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${1:-$ROOT/build/lightterm}

if [ -n "${LIGHTTERM_TEST_XVFB:-}" ]; then
    XVFB=$LIGHTTERM_TEST_XVFB
else
    XVFB=$(command -v Xvfb || true)
fi
if [ -z "$XVFB" ]; then
    echo "Xvfb saknas." >&2
    exit 1
fi
if [ ! -x "$BIN" ]; then
    echo "Binären saknas: $BIN" >&2
    exit 1
fi

TMP=$(mktemp -d)
export HOME=$TMP/home
export XDG_CONFIG_HOME=$TMP/cfg
export XDG_RUNTIME_DIR=$TMP/run
export LANG=C
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
DISP=:78
export DISPLAY=$DISP
# shellcheck disable=SC2086
"$XVFB" "$DISP" -screen 0 1280x800x24 -nolisten tcp ${LIGHTTERM_TEST_XVFB_OPTS:-} \
    >"$TMP/xvfb.log" 2>&1 &
XPID=$!
cleanup() {
    for p in $(jobs -p); do kill "$p" 2>/dev/null; done
    kill "$XPID" 2>/dev/null
    wait "$XPID" 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT
sleep 1

rss_kb() { # $1 = pid
    awk '/^VmRSS:/ {print $2}' "/proc/$1/status" 2>/dev/null || echo 0
}
pss_kb() {
    awk '/^Pss:/ {print $2}' "/proc/$1/smaps_rollup" 2>/dev/null || echo 0
}

echo "LightTerm-prestandamätning"
echo "Kärna: $(uname -srm)"
echo "Binär: $BIN ($(stat -c %s "$BIN") byte)"
echo
printf '%-38s %10s %10s %10s\n' "Fall" "RSS (kB)" "PSS (kB)" "Tid (ms)"
printf '%-38s %10s %10s %10s\n' "--------------------------------------" "----------" "----------" "----------"

measure() { # namn, kommando...
    local name=$1
    shift 1
    local t0 t1 pid peak=0
    t0=$(date +%s%N)
    "$BIN" --no-restore -e "$@" >/dev/null 2>&1 &
    pid=$!
    while kill -0 "$pid" 2>/dev/null; do
        local r
        r=$(rss_kb "$pid")
        [ "$r" -gt "$peak" ] && peak=$r
        sleep 0.05
    done
    wait "$pid" 2>/dev/null
    t1=$(date +%s%N)
    local ms=$(( (t1 - t0) / 1000000 ))
    printf '%-38s %10s %10s %10s\n' "$name" "$peak" "-" "$ms"
}

# 1. Starta och avsluta direkt
measure "Start + tom terminal (sh -c true)" sh -c 'sleep 1'

# 2. Fyll skärmen med färgad text
measure "1000 rader med färger" sh -c \
    'i=0; while [ $i -lt 1000 ]; do printf "\033[3%dmrad %d med text och åäö\033[0m\n" $((i % 8)) $i; i=$((i+1)); done; sleep 1'

# 3. Full scrollback (5000 rader) med ANSI-koder
measure "5000 rader (full scrollback)" sh -c \
    'i=0; while [ $i -lt 5000 ]; do printf "\033[38;2;%d;%d;%dm%04d\033[0m text med blandade tecken och \033[1mfetstil\033[0m\n" $((i % 255)) $(((i*7) % 255)) $(((i*13) % 255)) $i; i=$((i+1)); done; sleep 1'

# 4. Stora utskrifter (100 000 rader) – mäter hur lång tid binären lever kvar och minne
BIG_START=$(date +%s%N)
"$BIN" --no-restore -e sh -c \
    'i=0; while [ $i -lt 100000 ]; do printf "rad %d – snabb utskrift med text och siffror 0123456789\n" $i; i=$((i+1)); done; sleep 1' >/dev/null 2>&1 &
BPID=$!
BPERM=0
while kill -0 "$BPID" 2>/dev/null; do
    r=$(rss_kb "$BPID")
    [ "$r" -gt "$BPERM" ] && BPERM=$r
    sleep 0.05
done
wait "$BPID" 2>/dev/null
BIG_MS=$(( ($(date +%s%N) - BIG_START) / 1000000 ))
printf '%-38s %10s %10s %10s\n' "100 000 rader (högsta RSS)" "$BPERM" "-" "$BIG_MS"

# 5. Många flikar: öppna 3 extra flikar med xdotool och mät minnet
"$BIN" --no-restore -e sh -c 'sleep 6' >/dev/null 2>&1 &
MPID=$!
WID=""
for _ in $(seq 1 40); do
    WID=$(xdotool search --onlyvisible --class LightTerm 2>/dev/null | head -n 1)
    [ -n "$WID" ] && break
    sleep 0.1
done
if [ -n "$WID" ] && command -v xdotool >/dev/null 2>&1; then
    xdotool windowfocus --sync "$WID" 2>/dev/null || true
    sleep 0.2
    R0=$(rss_kb "$MPID")
    P0=$(pss_kb "$MPID")
    for _ in 1 2 3; do xdotool key ctrl+shift+t; sleep 0.4; done
    R1=$(rss_kb "$MPID")
    P1=$(pss_kb "$MPID")
    printf '%-38s %10s %10s %10s\n' "4 flikar (efter 3 nya)" "$R1" "$P1" "-"
    printf '%-38s %10s %10s %10s\n' "  varav 1 flik (före)" "$R0" "$P0" "-"
fi
kill -9 "$MPID" 2>/dev/null
wait "$MPID" 2>/dev/null
echo
echo "Klart."
