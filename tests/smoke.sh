#!/usr/bin/env bash
# Röktest för LightTerm: startar under Xvfb, kör kommandon, provar session
# och kontrollerar att AddressSanitizer/LeakSanitizer inte rapporterar fel.
set -u

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${BIN:-$ROOT/build/lightterm-x11}
ASAN_BIN=${ASAN_BIN:-$ROOT/build/lightterm-asan}
FAILS=0

fail() {
    echo "FAIL: $*" >&2
    FAILS=$((FAILS + 1))
}

pass() {
    echo "ok: $*"
}

# Hitta Xvfb (lokalt kan en wrapper i .deps användas via miljövariabler)
if [ -n "${LIGHTTERM_TEST_XVFB:-}" ]; then
    XVFB=$LIGHTTERM_TEST_XVFB
else
    XVFB=$(command -v Xvfb || true)
fi
if [ -z "$XVFB" ]; then
    echo "Hoppar över röktestet: Xvfb saknas." >&2
    exit 0
fi
if ! command -v xdotool >/dev/null 2>&1; then
    echo "Hoppar över röktestet: xdotool saknas." >&2
    exit 0
fi

TMP=$(mktemp -d)
export HOME=$TMP/home
export XDG_CONFIG_HOME=$TMP/cfg
export XDG_RUNTIME_DIR=$TMP/run
export LANG=C
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
DISP=:77
export DISPLAY=$DISP

# shellcheck disable=SC2086
"$XVFB" "$DISP" -screen 0 1024x768x24 -nolisten tcp ${LIGHTTERM_TEST_XVFB_OPTS:-} \
    >"$TMP/xvfb.log" 2>&1 &
XPID=$!
cleanup() {
    for p in $(jobs -p); do kill "$p" 2>/dev/null; done
    kill "$XPID" 2>/dev/null
    wait "$XPID" 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT
for _ in $(seq 1 50); do
    if xdotool getdisplaygeometry >/dev/null 2>&1; then break; fi
    sleep 0.1
done
if ! xdotool getdisplaygeometry >/dev/null 2>&1; then
    echo "Xvfb startade inte:" >&2
    cat "$TMP/xvfb.log" >&2
    exit 1
fi

SESSION=$XDG_CONFIG_HOME/lightterm/session

# 1. Hjälp och version på engelska och svenska
VER=$("$BIN" --version)
case "$VER" in *LightTerm*) pass "version: $VER" ;; *) fail "version: $VER" ;; esac
LANG=C "$BIN" --help | grep -q -- '--no-restore' && pass "help (en)" || fail "help saknar --no-restore"
LANG=sv_SE.UTF-8 "$BIN" --help | grep -q 'Användning' && pass "help (sv)" || fail "help på svenska"
if LANG=C "$BIN" --help | grep -q 'Användning'; then fail "help är svensk med LANG=C"; fi

wait_window() {
    # $1 = max tiondelar
    local n=${1:-40}
    for _ in $(seq 1 "$n"); do
        local id
        id=$(xdotool search --onlyvisible --class LightTerm 2>/dev/null | head -n 1)
        if [ -n "$id" ]; then echo "$id"; return 0; fi
        sleep 0.1
    done
    return 1
}

# 2. ASan/LSan: starta, kör ett kommando och avsluta rent
if [ -x "$ASAN_BIN" ]; then
    ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 "$ASAN_BIN" --no-restore \
        -e sh -c 'printf "hej\n"; sleep 1' >"$TMP/asan.out" 2>"$TMP/asan.err" &
    APID=$!
    if WID=$(wait_window 40); then
        pass "fönster skapat (asan)"
    else
        fail "inget fönster (asan)"
    fi
    wait "$APID"
    RC=$?
    if [ "$RC" -ne 0 ]; then
        fail "asan-binären avslutades med kod $RC"
    fi
    if grep -qE 'AddressSanitizer|LeakSanitizer|runtime error' "$TMP/asan.err"; then
        fail "sanitizer-rapport:"
        sed -n '1,40p' "$TMP/asan.err" >&2
    else
        pass "inga sanitizer-fel"
    fi
else
    fail "build/lightterm-asan saknas"
fi

# 3. Session: dela panel och öppna flik med tangentbord, kontrollera filen
"$BIN" --no-restore -e sh -c 'sleep 20' >/dev/null 2>&1 &
PID=$!
if WID=$(wait_window 40); then
    xdotool windowfocus --sync "$WID" 2>/dev/null || xdotool windowfocus "$WID" 2>/dev/null
    sleep 0.3
    xdotool key --clearmodifiers ctrl+shift+r
    sleep 0.6
    xdotool key --clearmodifiers ctrl+shift+t
    sleep 0.8
    if [ -f "$SESSION" ]; then
        pass "session sparad"
        grep -q '^S 0 ' "$SESSION" && pass "session har delad panel" || fail "session saknar delning"
        TABCOUNT=$(grep -c '^T ' "$SESSION" || true)
        [ "$TABCOUNT" -ge 2 ] && pass "session har $TABCOUNT flikar" || fail "session har $TABCOUNT flikar"
        grep -q '^L /' "$SESSION" && pass "session har katalog" || fail "session saknar katalog"
    else
        fail "sessionfilen skapades inte: $SESSION"
    fi
else
    fail "inget fönster (session)"
fi
kill -9 "$PID" 2>/dev/null
wait "$PID" 2>/dev/null

# 4. Återställ sessionen: starta utan kommando, kontrollera att delningen finns kvar
if [ -f "$SESSION" ]; then
    BEFORE=$(cat "$SESSION")
    "$BIN" >/dev/null 2>&1 &
    PID=$!
    if WID=$(wait_window 40); then
        sleep 1.0
        AFTER=$(cat "$SESSION" 2>/dev/null || true)
        if [ "$(printf '%s\n' "$AFTER" | grep -c '^S 0 ' || true)" -ge 1 ] &&
           [ "$(printf '%s\n' "$AFTER" | grep -c '^T ' || true)" -ge 2 ]; then
            pass "session återställd"
        else
            fail "sessionen återställdes inte (före: $(printf '%s' "$BEFORE" | wc -l) rader, efter: $(printf '%s' "$AFTER" | wc -l) rader)"
            printf '%s\n' "$AFTER" >&2
        fi
        xdotool windowfocus --sync "$WID" 2>/dev/null || true
        xdotool key --clearmodifiers ctrl+shift+q
        for _ in $(seq 1 30); do
            kill -0 "$PID" 2>/dev/null || break
            sleep 0.1
        done
    else
        fail "inget fönster vid återställning"
    fi
    if kill -0 "$PID" 2>/dev/null; then
        fail "programmet avslutades inte med Ctrl+Skift+Q"
        kill -9 "$PID" 2>/dev/null
    else
        if [ -f "$SESSION" ]; then
            fail "sessionfilen togs inte bort när alla fönster stängdes"
        else
            pass "sessionfil städad vid stängning"
        fi
    fi
    wait "$PID" 2>/dev/null
fi

# 5. --no-restore skapar en ny enkel session utan att läsa den gamla
"$BIN" --no-restore -e sh -c 'sleep 20' >/dev/null 2>&1 &
PID=$!
if WID=$(wait_window 40); then
    sleep 0.8
    LINE=$(grep -c '^T ' "$SESSION" 2>/dev/null || echo 0)
    [ "$LINE" -eq 1 ] && pass "--no-restore ignorerar gammal session" || fail "--no-restore gav $LINE flikar"
fi
kill -9 "$PID" 2>/dev/null
wait "$PID" 2>/dev/null


# 6. Fliknamn, stängningsbekräftelse och panelkontroll (X11)
export LIGHTTERM_STATUS_FILE=$TMP/rename.txt
"$BIN" --no-restore -e sh >/dev/null 2>&1 &
PID=$!
if WID=$(wait_window 40); then
    sleep 0.8
    xdotool windowfocus --sync "$WID" 2>/dev/null || true
    xdotool key --clearmodifiers alt+shift+n
    sleep 0.3
    xdotool key --clearmodifiers ctrl+u
    sleep 0.2
    xdotool type --delay 20 "min"
    sleep 0.2
    xdotool key Return
    sleep 0.4
    RN=$(cat "$TMP/rename.txt" 2>/dev/null || true)
    [ "$RN" = "min" ] && pass "X11: fliknamn" || fail "X11: fliknamn blev '$RN'"
    xdotool key --clearmodifiers ctrl+shift+q
    for _ in $(seq 1 30); do kill -0 "$PID" 2>/dev/null || break; sleep 0.1; done
fi
kill -9 "$PID" 2>/dev/null
wait "$PID" 2>/dev/null
unset LIGHTTERM_STATUS_FILE

"$BIN" --no-restore -e sh >/dev/null 2>&1 &
PID=$!
if WID=$(wait_window 40); then
    sleep 0.8
    xdotool windowfocus --sync "$WID" 2>/dev/null || true
    xdotool type --delay 20 "sleep 30"
    xdotool key Return
    sleep 0.4
    xdotool key --clearmodifiers ctrl+shift+w
    sleep 0.4
    if kill -0 "$PID" 2>/dev/null; then pass "X11: stängningsfråga"; else fail "X11: stängde trots barnprocess"; fi
    xdotool key Escape
    sleep 0.3
    if kill -0 "$PID" 2>/dev/null; then pass "X11: Esc avbryter stängning"; else fail "X11: Esc stängde fönstret"; fi
    xdotool key --clearmodifiers ctrl+shift+w
    sleep 0.3
    xdotool key Return
    for _ in $(seq 1 30); do kill -0 "$PID" 2>/dev/null || break; sleep 0.1; done
    if kill -0 "$PID" 2>/dev/null; then fail "X11: Retur stängde inte"; fi
fi
kill -9 "$PID" 2>/dev/null
wait "$PID" 2>/dev/null

"$BIN" --no-restore -e sh >/dev/null 2>&1 &
PID=$!
if WID=$(wait_window 40); then
    sleep 0.8
    xdotool windowfocus --sync "$WID" 2>/dev/null || true
    xdotool key --clearmodifiers ctrl+shift+r
    sleep 0.3
    xdotool key --clearmodifiers alt+shift+Right
    sleep 0.2
    xdotool key --clearmodifiers alt+shift+z
    sleep 0.2
    xdotool key --clearmodifiers alt+shift+z
    sleep 0.2
    xdotool key --clearmodifiers alt+shift+e
    sleep 0.6
    if kill -0 "$PID" 2>/dev/null; then pass "X11: panelkontroll"; else fail "X11: panelkontroll kraschade"; fi
    if [ -f "$SESSION" ] && grep -q '^S 0 ' "$SESSION"; then
        pass "X11: delningsförhållande sparat"
    else
        fail "X11: delningsförhållande saknas i sessionen"
    fi
    xdotool key --clearmodifiers ctrl+shift+q
    for _ in $(seq 1 30); do kill -0 "$PID" 2>/dev/null || break; sleep 0.1; done
fi
kill -9 "$PID" 2>/dev/null
wait "$PID" 2>/dev/null

if [ "$FAILS" -gt 0 ]; then
    echo "smoke: $FAILS fel" >&2
    exit 1
fi
echo "smoke: alla kontroller godkända"
exit 0
