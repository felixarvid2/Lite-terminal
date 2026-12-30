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
    echo "Röktestet kan inte köras: Xvfb saknas." >&2
    exit 1
fi
if ! command -v xdotool >/dev/null 2>&1; then
    echo "Röktestet kan inte köras: xdotool saknas." >&2
    exit 1
fi

TMP=$(mktemp -d)
export HOME=$TMP/home
export XDG_CONFIG_HOME=$TMP/cfg
export XDG_RUNTIME_DIR=$TMP/run
unset LC_ALL LC_MESSAGES
export LANG=C
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
source "$ROOT/tests/xvfb.sh"
lightterm_start_xvfb "$XVFB" "$TMP" 1024x768x24 || { rm -rf "$TMP"; exit 1; }
cleanup() {
    for p in $(jobs -p); do kill "$p" 2>/dev/null; done
    kill "$XPID" 2>/dev/null
    wait "$XPID" 2>/dev/null
    rm -rf "$TMP"
}
trap cleanup EXIT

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

# 1b. Skalintegration: länk, rättigheter och innehåll ska överleva.
mkdir -p "$HOME/dotfiles"
printf 'rad ett\0noll\nrad två' >"$HOME/dotfiles/bashrc"
chmod 640 "$HOME/dotfiles/bashrc"
ln -s dotfiles/bashrc "$HOME/.bashrc"
cp "$HOME/dotfiles/bashrc" "$TMP/bashrc.before"
echo y | "$BIN" --install-integration bash >/dev/null || fail "integration: installation"
grep -aq 'lightterm-integration.bash' "$HOME/dotfiles/bashrc" || fail "integration: raden saknas"
cmp -s "$TMP/bashrc.before" "$HOME/.bashrc.bak" || fail "integration: fel säkerhetskopia"
"$BIN" --remove-integration bash >/dev/null || fail "integration: borttagning"
printf '\n' >>"$TMP/bashrc.before"
cmp -s "$TMP/bashrc.before" "$HOME/dotfiles/bashrc" || fail "integration: innehållet ändrades"
[ -L "$HOME/.bashrc" ] || fail "integration: länken ersattes av en fil"
[ "$(stat -c %a "$HOME/dotfiles/bashrc" "$HOME/.bashrc.bak" | sort -u)" = 640 ] ||
    fail "integration: rättigheterna ändrades"
# Full disk: felet ska synas och filen vara orörd.
echo y | "$BIN" --install-integration bash >/dev/null
cp "$HOME/dotfiles/bashrc" "$TMP/bashrc.before"
if (ulimit -f 0; trap '' XFSZ; "$BIN" --remove-integration bash >/dev/null 2>&1); then
    fail "integration: skrivfel rapporterades inte"
fi
cmp -s "$TMP/bashrc.before" "$HOME/dotfiles/bashrc" || fail "integration: skrivfel förstörde filen"
rm -rf "$HOME/.bashrc" "$HOME/.bashrc.bak" "$HOME/dotfiles"
pass "skalintegration"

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
        head -n 10 "$TMP/asan.err" >&2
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
    "$BIN" --no-session >/dev/null 2>&1 &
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

# 6b. Skal som avslutas under en maximerad panel eller ett öppet namnfält.
# Felen är läsningar och skrivningar i frigjort minne, så ASan-bygget används.
asan_exit_case() {
    # $1 = namn, $2 = tangenter före avslutet, resten = kommando
    local name=$1 keys=$2 key alive=0
    shift 2
    ASAN_OPTIONS=detect_leaks=0 "$ASAN_BIN" --no-restore "$@" >/dev/null 2>"$TMP/exit.err" &
    PID=$!
    if WID=$(wait_window 40); then
        sleep 0.5
        xdotool windowfocus --sync "$WID" 2>/dev/null || true
        for key in $keys; do
            xdotool key --clearmodifiers "$key"
            sleep 0.5
        done
        if [ "$name" = "maximerad panel" ]; then
            xdotool type --delay 20 "exit"
            xdotool key Return
            sleep 0.8
        else
            sleep 2.2
        fi
        xdotool type --delay 20 "a"
        xdotool key Return
        sleep 0.4
        kill -0 "$PID" 2>/dev/null && alive=1
    fi
    if [ "$alive" = 1 ] && ! grep -qE 'AddressSanitizer|runtime error' "$TMP/exit.err"; then
        pass "X11: skal avslutas under $name"
    else
        fail "X11: skal avslutas under $name"
        sed -n '1,12p' "$TMP/exit.err" >&2
    fi
    kill -9 "$PID" 2>/dev/null
    wait "$PID" 2>/dev/null
}
if [ -x "$ASAN_BIN" ]; then
    asan_exit_case "maximerad panel" "ctrl+shift+r alt+shift+z" -e sh
    asan_exit_case "namnbyte" "ctrl+shift+t alt+1 alt+shift+n" -e sh -c 'sleep 3.5'
fi

# 7. Beständiga sessioner i X11: nya flikar och paneler följer med efter stäng
# och attach. Riktiga LightTerm-fönster mot Xvfb; servern äger alla panel-PTY:er.
export XDG_STATE_HOME=$TMP/state
mkdir -p "$XDG_STATE_HOME"
ST=$XDG_STATE_HOME/lightterm/sessions.state
cat > "$HOME/tt.sh" <<'TT'
printf '\033]0;%s\007' "$1"
TT

x11_sess_open() {
    "$BIN" attach xflow -e sh >/dev/null 2>&1 &
    XPID=$!
    if ! WID=$(wait_window "${1:-40}"); then
        kill -9 "$XPID" 2>/dev/null
        wait "$XPID" 2>/dev/null
        return 1
    fi
    xdotool windowfocus --sync "$WID" 2>/dev/null || xdotool windowfocus "$WID" 2>/dev/null
    sleep 0.8
    return 0
}

x11_sess_close() {
    xdotool key --clearmodifiers ctrl+shift+q
    for _ in $(seq 1 40); do kill -0 "$XPID" 2>/dev/null || break; sleep 0.1; done
    if kill -0 "$XPID" 2>/dev/null; then
        kill -9 "$XPID" 2>/dev/null
        wait "$XPID" 2>/dev/null
        return 1
    fi
    wait "$XPID" 2>/dev/null
    return 0
}

x11_sess_title() {
    xdotool getwindowname "$WID" 2>/dev/null
}

x11_sess_set_title() {
    xdotool type --delay 20 --clearmodifiers "sh $HOME/tt.sh $1"
    xdotool key Return
    sleep 0.7
}

x11_sess_expect() {
    local what=$1 want=$2 got
    got=$(x11_sess_title)
    case "$got" in
    *"$want"*) pass "$what" ;;
    *) fail "$what: väntade '$want', fick '$got'" ;;
    esac
}

rm -f "$ST"
if x11_sess_open 40; then
    x11_sess_set_title BASEONE
    x11_sess_expect "X11 session: flik 1" 'BASEONE'
    xdotool key --clearmodifiers ctrl+shift+t
    sleep 0.6
    x11_sess_set_title TABTWO
    x11_sess_expect "X11 session: ny flik" 'TABTWO'
    xdotool key --clearmodifiers ctrl+shift+r
    sleep 0.6
    x11_sess_set_title SPLITONE
    x11_sess_expect "X11 session: ny panel" 'SPLITONE'
    sleep 0.4
    NS=$(grep -c '^S ' "$ST" 2>/dev/null || true)
    NL=$(grep -c '^L xflow ' "$ST" 2>/dev/null || true)
    [ "$NS" = "3" ] && pass "X11 session: 3 paneler i tillståndet" || fail "X11 session: väntade 3 paneler, fick $NS"
    [ "$NL" = "1" ] && pass "X11 session: layout sparas" || fail "X11 session: layout saknas i tillståndet"
    PIDS=$(grep '^S ' "$ST" | awk '{print $4}' | tr '\n' ' ')
    x11_sess_close && pass "X11 session: stängning avslutade fönstret" || fail "X11 session: stängning avslutade inte fönstret"
    sleep 0.3
    NS=$(grep -c '^S ' "$ST" 2>/dev/null || true)
    PIDS2=$(grep '^S ' "$ST" | awk '{print $4}' | tr '\n' ' ')
    [ "$NS" = "3" ] && [ "$PIDS2" = "$PIDS" ] && pass "X11 session: stängning behåller panelerna" || \
        fail "X11 session: stängning ändrade tillståndet ($NS paneler)"
    if x11_sess_open 40; then
        x11_sess_expect "X11 attach: aktiv panel" 'SPLITONE'
        xdotool key --clearmodifiers ctrl+Prior
        sleep 0.6
        x11_sess_expect "X11 attach: flik 1" 'BASEONE'
        xdotool key --clearmodifiers ctrl+Next
        sleep 0.6
        x11_sess_expect "X11 attach: flik 2" 'SPLITONE'
        xdotool mousemove 150 150 click 1
        sleep 0.6
        x11_sess_expect "X11 attach: delad panel" 'TABTWO'
        x11_sess_set_title RESTORED
        x11_sess_expect "X11 attach: skalet lever" 'RESTORED'
        x11_sess_close
        # Serveravslut: borttagen socket får inte skriva över tillståndet.
        BEFORE=$(cat "$ST" 2>/dev/null)
        rm -f "$XDG_RUNTIME_DIR"/lightterm-session-*.sock
        sleep 2.2
        AFTER=$(cat "$ST" 2>/dev/null)
        [ -n "$BEFORE" ] && [ "$AFTER" = "$BEFORE" ] && pass "X11 serveravslut behåller tillståndet" || \
            fail "X11 serveravslut: tillståndet ändrades"
        if x11_sess_open 60; then
            x11_sess_set_title NEW1
            x11_sess_expect "X11 återställning: aktiv panel" 'NEW1'
            xdotool key --clearmodifiers ctrl+Prior
            sleep 0.6
            x11_sess_set_title NEW2
            x11_sess_expect "X11 återställning: flik 1" 'NEW2'
            xdotool key --clearmodifiers ctrl+Next
            sleep 0.6
            x11_sess_expect "X11 återställning: flik 2" 'NEW1'
            xdotool mousemove 150 150 click 1
            sleep 0.6
            x11_sess_set_title NEW3
            x11_sess_expect "X11 återställning: vänster skal" 'NEW3'
            NS=$(grep -c '^S ' "$ST" 2>/dev/null || true)
            [ "$NS" = "3" ] && pass "X11 återställning: 3 paneler" || fail "X11 återställning: väntade 3 paneler, fick $NS"
            x11_sess_close
        fi
        "$BIN" kill xflow >/dev/null 2>&1 && pass "X11 session: kill" || fail "X11 session: kill"
    fi
fi

# Session commands (kräver ingen skärm)
OUT=$("$BIN" sessions 2>/dev/null)
case "$OUT" in *"No sessions"*) pass "sessions utan server" ;; *) fail "sessions utan server: $OUT" ;; esac
DISPLAY= "$BIN" attach smoke-sess >/dev/null 2>&1 || true
sleep 0.3
SO=$(stat -c '%a' "$XDG_RUNTIME_DIR"/lightterm-session-*.sock 2>/dev/null | head -n1)
[ "$SO" = "600" ] && pass "sessionssocket 0600" || fail "sessionssocket rättighet: $SO"
(printf 'echo SMOKE_SESSION_OK\n'; sleep 0.4) |
    timeout 2 "$BIN" --session-bridge smoke-sess >"$TMP/sess.out" 2>&1 || true
grep -aq "SMOKE_SESSION_OK" "$TMP/sess.out" && pass "session bridge" || fail "session bridge"
"$BIN" sessions 2>/dev/null | grep -q "smoke-sess" && pass "sessions listar" || fail "sessions listar inte"
"$BIN" detach smoke-sess >/dev/null 2>&1 && pass "detach" || fail "detach"
"$BIN" kill smoke-sess >/dev/null 2>&1 && pass "kill" || fail "kill"

if [ "$FAILS" -gt 0 ]; then
    echo "smoke: $FAILS fel" >&2
    exit 1
fi
echo "smoke: alla kontroller godkända"
exit 0
