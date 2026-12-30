#!/usr/bin/env bash
# Prestandamätning för LightTerm.
# Mäter minne (RSS/PSS), tidsåtgång, ledig CPU och tangent-till-skärm under
# Xvfb (X11) och med den falska kompositören (Wayland).
# Användning: benchmarks/bench.sh [x11-binär] [wayland-binär]
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${1:-$ROOT/build/lightterm-x11}
WBIN=${2:-$ROOT/build/lightterm-wayland}
HARNESS=${HARNESS:-$ROOT/build/wl_harness}

if [ -n "${LIGHTTERM_TEST_XVFB:-}" ]; then
    XVFB=$LIGHTTERM_TEST_XVFB
else
    XVFB=$(command -v Xvfb || true)
fi

TMP=$(mktemp -d)
export HOME=$TMP/home
export XDG_CONFIG_HOME=$TMP/cfg
export XDG_RUNTIME_DIR=$TMP/run
export LANG=C
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
CLK_TCK=$(getconf CLK_TCK 2>/dev/null || echo 100)

cleanup() {
    for p in $(jobs -p); do kill "$p" 2>/dev/null; done
    rm -rf "$TMP"
}
trap cleanup EXIT

rss_kb() { # $1 = pid
    awk '/^VmRSS:/ {rss=$2} END {print rss+0}' "/proc/$1/status" 2>/dev/null || echo 0
}
# GNU timeout startar bakänden i en barnprocess. Mät programmet, inte timeout.
timed_child() {
    ps -o pid= --ppid "$1" | awk 'NR == 1 { child = $1 } END { print child+0 }'
}
pss_kb() {
    awk '/^Pss:/ {print $2}' "/proc/$1/smaps_rollup" 2>/dev/null || echo 0
}
cpu_ms() { # $1 = pid, CPU-tid i millisekunder (utime + stime)
    local stat
    stat=$(cat "/proc/$1/stat" 2>/dev/null) || { echo 0; return; }
    stat=${stat##*) }
    set -- $stat
    echo $(((${12} + ${13}) * 1000 / CLK_TCK))
}

echo "LightTerm-prestandamätning"
echo "Kärna: $(uname -srm)"
echo "X11-binär: $BIN ($(stat -c %s "$BIN" 2>/dev/null || echo 0) byte)"
echo "Wayland-binär: $WBIN ($(stat -c %s "$WBIN" 2>/dev/null || echo 0) byte)"
echo

# ---------------------------------------------------------------------------
# X11 under Xvfb
# ---------------------------------------------------------------------------
XVFB_OK=1
if [ -z "$XVFB" ] || [ ! -x "$BIN" ]; then
    XVFB_OK=0
else
    source "$ROOT/tests/xvfb.sh"
    if ! lightterm_start_xvfb "$XVFB" "$TMP" 1280x800x24; then
        echo "Xvfb startade inte – hoppar över X11-mätningar."
        echo
        XVFB_OK=0
    fi
fi
if [ "$XVFB_OK" = 0 ]; then
    [ -x "$BIN" ] && [ -n "$XVFB" ] || echo "Xvfb eller X11-binären saknas – hoppar över X11-mätningar."
    echo
else
    echo "X11 (Xvfb 1280x800)"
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
    measure "Start + tom terminal (sleep 1)" sh -c 'sleep 1'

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

    # 4b. Ihållande utdata: 40 MB från yes.
    measure "Ihållande utdata (yes 40 MB)" sh -c 'yes 2>/dev/null | head -c 40000000; true; sleep 0'

    # 4c. Bildtung scrollback: många små Sixel-bilder.
    measure "Bildtung scrollback (300 Sixel)" sh -c \
        'i=0; while [ $i -lt 300 ]; do printf "\033Pq\0421;1;1;1#1!4~\033\\\\"; i=$((i+1)); done; sleep 1'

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

    # 5b. Åtta paneler och sökning i full scrollback.
    "$BIN" --no-restore -e sh -c 'sleep 8' >/dev/null 2>&1 &
    PPID8=$!
    WID=""
    for _ in $(seq 1 40); do
        WID=$(xdotool search --onlyvisible --class LightTerm 2>/dev/null | head -n 1)
        [ -n "$WID" ] && break
        sleep 0.1
    done
    if [ -n "$WID" ] && command -v xdotool >/dev/null 2>&1; then
        xdotool windowfocus --sync "$WID" 2>/dev/null || true
        sleep 0.2
        for _ in 1 2 3; do
            xdotool key --clearmodifiers ctrl+shift+r
            sleep 0.3
        done
        xdotool key --clearmodifiers ctrl+shift+d
        sleep 0.3
        printf '%-38s %10s %10s %10s\n' "5 paneler (delade)" "$(rss_kb "$PPID8")" "$(pss_kb "$PPID8")" "-"
        xdotool key --clearmodifiers ctrl+shift+f
        sleep 0.3
        xdotool type --delay 5 'rad 99999'
        sleep 0.5
        printf '%-38s %10s %10s %10s\n' "Sökning i full scrollback" "$(rss_kb "$PPID8")" "$(pss_kb "$PPID8")" "-"
        xdotool key Escape
    fi
    kill -9 "$PPID8" 2>/dev/null
    wait "$PPID8" 2>/dev/null

    # 6. Ledig CPU: markören blinkar, inget annat händer.
    "$BIN" --no-restore -e sh -c 'sleep 6' >/dev/null 2>&1 &
    IPID=$!
    sleep 1.5
    C0=$(cpu_ms "$IPID")
    sleep 2
    C1=$(cpu_ms "$IPID")
    echo
    echo "Ledig CPU (X11, 2 s): $(( (C1 - C0) / 20 ))% av en kärna"
    kill -9 "$IPID" 2>/dev/null
    wait "$IPID" 2>/dev/null

    # 7. Tangent-till-skärm: tid från xdotool key till att skärmbilden ändras.
    if command -v xdotool >/dev/null 2>&1 && command -v xwd >/dev/null 2>&1; then
        "$BIN" --no-restore -e sh -c 'sleep 8' >/dev/null 2>&1 &
        LPID=$!
        WID=""
        for _ in $(seq 1 40); do
            WID=$(xdotool search --onlyvisible --class LightTerm 2>/dev/null | head -n 1)
            [ -n "$WID" ] && break
            sleep 0.1
        done
        if [ -n "$WID" ]; then
            xdotool windowfocus --sync "$WID" 2>/dev/null || true
            sleep 0.5
            BASE=$(xwd -root -silent 2>/dev/null | md5sum)
            TOTAL=0
            RUNS=5
            for _ in $(seq 1 "$RUNS"); do
                T0=$(date +%s%N)
                xdotool key a
                for _ in $(seq 1 50); do
                    NOW=$(xwd -root -silent 2>/dev/null | md5sum)
                    [ "$NOW" != "$BASE" ] && break
                done
                T1=$(date +%s%N)
                TOTAL=$((TOTAL + (T1 - T0) / 1000000))
                BASE=$NOW
                sleep 0.3
            done
            echo "Tangent-till-skärm (X11, medel av $RUNS): $((TOTAL / RUNS)) ms (xwd-upplösning cirka 20 ms)"
        fi
        kill -9 "$LPID" 2>/dev/null
        wait "$LPID" 2>/dev/null
    else
        echo "Tangent-till-skärm: hoppar över (xdotool eller xwd saknas)"
    fi
    kill "$XPID" 2>/dev/null
    wait "$XPID" 2>/dev/null
    echo
fi

# ---------------------------------------------------------------------------
# Wayland med falsk kompositör (wl_harness)
# ---------------------------------------------------------------------------
if [ ! -x "$WBIN" ] || [ ! -x "$HARNESS" ]; then
    echo "Wayland-binären eller wl_harness saknas – hoppar över Wayland-mätningar."
else
    echo "Wayland (wl_harness 900x600)"
    SOCK="wl-bench-$$"
    "$HARNESS" "$SOCK" >"$TMP/harness.log" 2>&1 &
    HPID=$!
    sleep 0.5
    run_wl() { # namn, kommando...
        local name=$1
        shift 1
        local t0 t1 pid peak=0 rc
        t0=$(date +%s%N)
        WAYLAND_DISPLAY=$SOCK LIGHTTERM_WL_DUMP="$TMP/bench.png" \
            LIGHTTERM_WL_DUMP_DELAY_MS=1200 LIGHTTERM_WL_DUMP_EXIT=1 \
            timeout 20 "$WBIN" -e "$@" >/dev/null 2>&1 &
        pid=$!
        while kill -0 "$pid" 2>/dev/null; do
            local r
            r=$(rss_kb "$(timed_child "$pid")")
            [ "$r" -gt "$peak" ] && peak=$r
            sleep 0.05
        done
        wait "$pid" 2>/dev/null
        rc=$?
        t1=$(date +%s%N)
        printf '%-38s %10s %10s %10s\n' "$name" "$peak" "-" "$(( (t1 - t0) / 1000000 ))"
    }
    printf '%-38s %10s %10s %10s\n' "Fall" "RSS (kB)" "PSS (kB)" "Tid (ms)"
    printf '%-38s %10s %10s %10s\n' "--------------------------------------" "----------" "----------" "----------"
    run_wl "Start + 1000 rader (skärmdump)" sh -c \
        'i=0; while [ $i -lt 1000 ]; do printf "\033[3%dmrad %d\033[0m\n" $((i % 8)) $i; i=$((i+1)); done; sleep 2'

    # Ledig CPU på Wayland: bara markörens blinkning ritas.
    WAYLAND_DISPLAY=$SOCK timeout 10 "$WBIN" -e sh -c 'sleep 6' >/dev/null 2>&1 &
    IPID=$!
    sleep 1.5
    CLIENT_PID=$(timed_child "$IPID")
    C0=$(cpu_ms "$CLIENT_PID")
    sleep 2
    C1=$(cpu_ms "$CLIENT_PID")
    echo
    echo "Ledig CPU (Wayland, 2 s): $(( (C1 - C0) / 20 ))% av en kärna"
    kill "$IPID" 2>/dev/null
    wait "$IPID" 2>/dev/null
    kill "$HPID" 2>/dev/null
    wait "$HPID" 2>/dev/null
    echo
fi

echo "Klart."
