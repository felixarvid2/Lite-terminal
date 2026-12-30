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
    if [ -n "${APP:-}" ] && [ -x "$APP" ] && [ -S "$XDG_RUNTIME_DIR/lightterm-session-$(id -u).sock" ]; then
        "$APP" sessions 2>/dev/null | while IFS=$'\t' read -r n _; do
            [ -n "$n" ] && [ "$n" != "No" ] && "$APP" kill "$n" >/dev/null 2>&1
        done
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
send getprim
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
prim:*ARKER*) ;;
*) fail "select: primärvalet saknar 'ARKER' ('$GOT')" ;;
esac
finish_case

# 9b. Den egna kopian, sedan främmande text två gånger, klistras in i cat.
start_case repaste 4800 -e sh
sleep 1.0
send 'type echo MARKER123' 'key 28 1 0' 'key 28 0 0'
sleep 0.3
send 'move 20 68' 'press 1 20 68' 'move 110 68' 'release 1 110 68' 'combo 5 46'
sleep 0.2
send 'type cat > repaste' 'key 28 1 0' 'key 28 0 0'
sleep 0.2
send 'combo 5 47'
sleep 0.2
send 'click 2 120 160'
sleep 0.2
send 'type _'
send 'clip FRAMMANDE'
read -r -t 3 GOT <&${H[0]} || true
sleep 0.2
send 'combo 5 47'
sleep 0.3
send 'combo 5 47'
sleep 0.3
send 'type _' 'pclip PRIMAR'
read -r -t 3 GOT <&${H[0]} || true
sleep 0.2
send 'click 2 120 160'
sleep 0.3
send 'click 2 120 160'
sleep 0.3
send 'key 28 1 0' 'key 28 0 0'
sleep 0.3
GOT=$(cat "$HOME/repaste" repaste 2>/dev/null)
rm -f repaste
case "$GOT" in
*ARKER*ARKER*_FRAMMANDEFRAMMANDE_PRIMARPRIMAR) ;;
*) fail "repaste: fel text klistrades in ('$GOT')" ;;
esac
finish_case

# 9c. Svarstid: 20 frågor med uppehåll, så att fönstret hinner somna emellan.
start_case latency 3000 -e bash -c 'stty -echo; s=${EPOCHREALTIME/[.,]/}; for i in {1..20}; do sleep 0.03; printf "\033[6n"; read -rsd R; done; e=${EPOCHREALTIME/[.,]/}; echo $(((e - s) / 1000)) > "$HOME/latency"; sleep 9'
finish_case
MS=$(cat "$HOME/latency" 2>/dev/null)
if [ -z "$MS" ] || [ "$MS" -gt 1600 ]; then
    fail "latency: 20 svar tog ${MS:-för många} ms"
fi

# 9d. En klient som ansluter och tiger får inte frysa fönstret.
start_case silent 3600 -e sh
sleep 1.0
python3 -c 'import socket, sys, time
s = socket.socket(socket.AF_UNIX)
s.connect(sys.argv[1])
time.sleep(6)' "$XDG_RUNTIME_DIR"/lightterm*-wayland-"$SOCK".sock &
SILENT=$!
sleep 0.3
send 'type echo x > silent' 'key 28 1 0' 'key 28 0 0'
sleep 1.2
if [ ! -e "$HOME/silent" ] && [ ! -e silent ]; then
    fail "silent: fönstret fryser när en klient inte skickar något"
fi
rm -f silent
finish_case
kill "$SILENT" 2>/dev/null
wait "$SILENT" 2>/dev/null

# 10. Dra i delningslinjen.
start_case divdrag 2400 -e sh
sleep 1.0
send 'combo 5 19'
sleep 0.3
send 'move 450 250' 'press 1 450 250' 'move 420 250' 'move 370 250' 'release 1 370 250'
finish_case

# 10b. Dra en flik förbi de andra i sidhuvudet.
start_case tabdrag 2600 -e sh
sleep 1.0
send 'combo 5 20'
sleep 0.3
send 'combo 5 20'
sleep 0.3
send 'move 90 17' 'press 1 90 17' 'move 160 17' 'move 250 17' 'release 1 250 17'
sleep 0.3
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

# 12. Inmatningsmetod (text-input-v3): commit_string skriver i skalet.
start_case ime 3400 -e sh
sleep 1.0
send info
INFO=""
read -r -t 3 INFO <&${H[0]} || true
case "$INFO" in
info:*ti=1) ;;
*) fail "ime: inmatningsmetoden aktiverades inte ('$INFO')" ;;
esac
send 'imesend echo IMEOK'
IMLINE=""
read -r -t 3 IMLINE <&${H[0]} || true
if [ "$IMLINE" != "im:sent" ]; then
    fail "ime: imsend misslyckades ('$IMLINE')"
fi
sleep 0.3
send 'key 28 1 0' 'key 28 0 0'
sleep 0.3
send 'combo 5 30' 'combo 5 46'
sleep 0.4
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:*IMEOK*) ;;
*) fail "ime: texten från inmatningsmetoden saknas ('$GOT')" ;;
esac
finish_case

# 13. Bråkdels-skalning: 150 % ger en 1350x900-buffert.
start_case fscale 3000 -e sh
sleep 1.0
send 'scale 150'
SCL=""
read -r -t 3 SCL <&${H[0]} || true
if [ "$SCL" != "scale:sent" ]; then
    fail "fscale: scale skickades inte ('$SCL')"
fi
sleep 0.5
send info
INFO=""
read -r -t 3 INFO <&${H[0]} || true
case "$INFO" in
info:900x600*) ;;
*) fail "fscale: viewportens storlek är fel ('$INFO')" ;;
esac
send 'type echo SCALE' 'key 28 1 0' 'key 28 0 0'
finish_case
if command -v od >/dev/null 2>&1 && [ -s "$WORK/fscale.png" ]; then
    set -- $(od -An -tu1 -j16 -N8 "$WORK/fscale.png" 2>/dev/null)
    if [ "$#" -eq 8 ]; then
        PW=$(( $1 * 16777216 + $2 * 65536 + $3 * 256 + $4 ))
        PH=$(( $5 * 16777216 + $6 * 65536 + $7 * 256 + $8 ))
        if [ "$PW" != "1350" ] || [ "$PH" != "900" ]; then
            fail "fscale: bilddumpen är ${PW}x${PH}, väntade 1350x900"
        fi
    fi
fi

# 14. Primärval: medelklick klistrar in från primärvalet.
start_case primary 3400 -e sh
sleep 1.0
send 'pclip hi-from-primary'
PR=""
read -r -t 3 PR <&${H[0]} || true
if [ "$PR" != "pclip-ready" ]; then
    fail "primary: pclip startade inte ('$PR')"
fi
sleep 0.3
send 'click 2 120 80'
sleep 0.4
send 'combo 5 30' 'combo 5 46'
sleep 0.4
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:*hi-from-primary*) ;;
*) fail "primary: medelklick klistrade inte in primärvalet ('$GOT')" ;;
esac
finish_case

# 15. Släppt fil: sökvägen citeras för skalet.
start_case drop 3400 -e sh
sleep 1.0
send 'drop file:///tmp/my%20file.txt'
DR=""
read -r -t 3 DR <&${H[0]} || true
if [ "$DR" != "drop:sent" ]; then
    fail "drop: släppet skickades inte ('$DR')"
fi
sleep 0.4
send 'combo 5 30' 'combo 5 46'
sleep 0.4
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:*"'/tmp/my file.txt'"*) ;;
*) fail "drop: den citerade sökvägen saknas ('$GOT')" ;;
esac
finish_case

# 16. Två släppta filer frågar först; Retur klistrar in dem.
start_case drop2 3600 -e sh
sleep 1.0
send 'drop file:///tmp/a.txt\nfile:///tmp/b.txt'
DR=""
read -r -t 3 DR <&${H[0]} || true
sleep 0.4
send 'key 28 1 0' 'key 28 0 0'
sleep 0.3
send 'combo 5 30' 'combo 5 46'
sleep 0.4
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:*"/tmp/a.txt"*"'/tmp/b.txt'"*) ;;
clip:*"/tmp/a.txt"*b.txt*) ;;
*) fail "drop2: de släppta filerna saknas ('$GOT')" ;;
esac
finish_case

# Sant om PNG-filen innehåller en pixel nära färgen (r,g,b).
png_has_color() {
    python3 - "$1" "$2" "$3" "$4" "${5:-0}" "${6:-0}" "${7:-100000}" "${8:-100000}" <<'PY'
import sys, zlib, struct
path = sys.argv[1]
tr, tg, tb = map(int, sys.argv[2:5])
x0, y0, x1, y1 = map(int, sys.argv[5:9])
d = open(path, 'rb').read()
pos = 8
idat = b''
w = h = ct = 0
while pos < len(d):
    ln, typ = struct.unpack('>I4s', d[pos:pos + 8])
    chunk = d[pos + 8:pos + 8 + ln]
    pos += 12 + ln
    if typ == b'IHDR':
        w, h, bd, ct, _, _, il = struct.unpack('>IIBBBBB', chunk)
    elif typ == b'IDAT':
        idat += chunk
    elif typ == b'IEND':
        break
raw = zlib.decompress(idat)
bpp = {2: 3, 6: 4}[ct]
stride = w * bpp
prev = bytearray(stride)
p = 0
found = False
for y in range(h):
    f = raw[p]
    p += 1
    line = bytearray(raw[p:p + stride])
    p += stride
    for i in range(stride):
        a = line[i - bpp] if i >= bpp else 0
        b = prev[i]
        c = prev[i - bpp] if i >= bpp else 0
        if f == 1:
            line[i] = (line[i] + a) & 255
        elif f == 2:
            line[i] = (line[i] + b) & 255
        elif f == 3:
            line[i] = (line[i] + ((a + b) >> 1)) & 255
        elif f == 4:
            pa = abs(b - c)
            pb = abs(a - c)
            pc = abs(a + b - 2 * c)
            pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
            line[i] = (line[i] + pr) & 255
    if not found:
        for x in range(max(0, x0) * bpp, min(w, x1) * bpp, bpp):
            if not (y0 <= y < y1):
                break
            r, g, bl = line[x], line[x + 1], line[x + 2]
            if ct == 6:
                al = line[x + 3]
                r = (r * al) // 255
                g = (g * al) // 255
                bl = (bl * al) // 255
            if abs(r - tr) <= 8 and abs(g - tg) <= 8 and abs(bl - tb) <= 8:
                found = True
                break
    prev = line
sys.exit(0 if found else 1)
PY
}

# 20. Skadehantering: stilla fönster ritar bara markörens ruta.
start_case damage 3200 -e sh
sleep 1.4
send dmg
DMG=""
read -r -t 3 DMG <&${H[0]} || true
case "$DMG" in
dmg:*) ;;
*) fail "damage: inget svar ('$DMG')" ;;
esac
IFS=, read -r _dx _dy _dw _dh <<< "${DMG#dmg:}"
if [ -z "${_dw:-}" ] || [ -z "${_dh:-}" ]; then
    fail "damage: kunde inte läsa omfånget ('$DMG')"
elif [ "$_dw" -le 0 ] || [ "$_dh" -le 0 ] || [ $((_dw * _dh)) -ge $((900 * 600 / 4)) ]; then
    fail "damage: skadeområdet är för stort ('$DMG')"
fi
finish_case

# 21. Emoji-reserv: bildbaserad glyf när teckensnittet saknar tecknet.
# Stäng av installerade emoji-teckensnitt så att reservbilden alltid ritas.
printf '\360\237\230\200 \360\237\232\200\n' > "$WORK/em.txt"
FC_OLD_SET=0
if [ "${FONTCONFIG_FILE+x}" = x ]; then
    FC_OLD=$FONTCONFIG_FILE
    FC_OLD_SET=1
fi
FC_FONT=$(fc-match -f '%{file}' 'DejaVu Sans Mono' 2>/dev/null || true)
FC_DIR=$(dirname "${FC_FONT:-/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf}")
cat > "$WORK/fonts.conf" <<EOF
<?xml version="1.0"?>
<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">
<fontconfig>
  <dir>$FC_DIR</dir>
  <cachedir>$WORK/fc-cache</cachedir>
</fontconfig>
EOF
export FONTCONFIG_FILE=$WORK/fonts.conf
start_case emoji 3200 -e sh
sleep 1.0
send "type cat $WORK/em.txt" 'key 28 1 0' 'key 28 0 0'
sleep 0.3
finish_case
if [ "$FC_OLD_SET" = 1 ]; then export FONTCONFIG_FILE=$FC_OLD; else unset FONTCONFIG_FILE; fi
if [ -s "$WORK/emoji.png" ] && ! png_has_color "$WORK/emoji.png" 230 57 70 0 40 120 110; then
    fail "emoji: ingen raket-emoji i skärmdumpen"
fi


# 22. Sökräkning: fältet visar träffens nummer och antalet träffar.
export LIGHTTERM_STATUS_FILE=$WORK/status.txt
start_case searchcount 3200 -e sh
sleep 1.0
send 'type seq 9 3 20' 'key 28 1 0' 'key 28 0 0'
sleep 0.4
send 'combo 5 33'
sleep 0.2
send 'type 1'
sleep 0.4
ST=""
[ -f "$WORK/status.txt" ] && ST=$(cat "$WORK/status.txt")
case "$ST" in
*" 3") ;;
*) fail "searchcount: väntade en träffsiffra av 3, fick '$ST'" ;;
esac
FIRST=$ST
send 'key 28 1 0' 'key 28 0 0'
sleep 0.3
ST=""
[ -f "$WORK/status.txt" ] && ST=$(cat "$WORK/status.txt")
case "$ST" in
*" 3") ;;
*) fail "searchcount: väntade en träffsiffra av 3, fick '$ST'" ;;
esac
if [ "$ST" = "$FIRST" ]; then
    fail "searchcount: träffnumret ändrades inte ('$ST')"
fi
finish_case
unset LIGHTTERM_STATUS_FILE

# 23. Blockmarkering: Alt+drag kopierar en rektangel.
start_case block 3200 -e sh
sleep 1.0
send 'type seq 90 5 95' 'key 28 1 0' 'key 28 0 0'
sleep 0.4
send 'key 56 1 8' 'move 12 70' 'press 1 12 70' 'move 20 88' 'release 1 20 88' 'key 56 0 0'
sleep 0.3
send 'combo 5 46'
sleep 0.4
send getclip
GOT=""
read -r -t 3 GOT <&${H[0]} || true
case "$GOT" in
clip:*"90"*"95"*) ;;
*) fail "block: blockmarkeringen saknar '90' och '95' ('$GOT')" ;;
esac
finish_case

# 24. Redigerarlänkar: fil:rad:kolumn öppnas med rad och kolumn som egna argument.
cat > "$WORK/ed.sh" <<'EOS'
#!/bin/sh
printf '%s\n' "$@" > "$(dirname "$0")/ed.args"
EOS
chmod +x "$WORK/ed.sh"
: > "$WORK/t.txt"
export VISUAL=$WORK/ed.sh
start_case editor 3400 -e sh
sleep 1.0
send "type echo $WORK/t.txt:12:4" 'key 28 1 0' 'key 28 0 0'
sleep 0.5
send 'key 29 1 4' 'click 1 20 68' 'key 29 0 0'
sleep 0.6
finish_case
unset VISUAL
EA=""
[ -f "$WORK/ed.args" ] && EA=$(tr '\n' '|' < "$WORK/ed.args")
case "$EA" in
*"+12|+4|$WORK/t.txt|"*) ;;
*) fail "editor: fel argument till redigeraren ('$EA')" ;;
esac


# 25. Byt namn på flik: Alt+Shift+N, skriv nytt namn, spara i sessionen.
export LIGHTTERM_STATUS_FILE=$WORK/rename.txt
start_case rename 3200 -e sh
sleep 1.0
send 'key 49 1 9' 'key 49 0 9' 'key 0 0 0'
sleep 0.3
send 'combo 4 22'
sleep 0.2
send 'type min'
sleep 0.2
send 'key 28 1 0' 'key 28 0 0'
sleep 0.3
finish_case
unset LIGHTTERM_STATUS_FILE
RN=""
[ -f "$WORK/rename.txt" ] && RN=$(cat "$WORK/rename.txt")
if [ "$RN" != "min" ]; then
    fail "rename: väntade fliknamnet 'min', fick '$RN'"
fi

# 25b. Skal som avslutas under en maximerad panel eller ett öppet namnfält.
# Felen är läsningar och skrivningar i frigjort minne, så ASan-bygget används
# när det finns. Läckkontrollen är av: fontconfig behåller minne vid avslut.
PLAIN_APP=$APP
APP=${ASAN_BIN:-$APP}
export ASAN_OPTIONS=detect_leaks=0
start_case maxexit 3800 -e sh
sleep 1.0
send 'combo 5 19'
sleep 0.5
send 'combo 9 44'
sleep 0.3
send 'type exit' 'key 28 1 0' 'key 28 0 0'
sleep 0.6
send 'type echo kvar' 'key 28 1 0' 'key 28 0 0'
finish_case

start_case renameexit 5200 -e sh -c 'sleep 3'
sleep 1.0
send 'combo 5 20'
sleep 0.4
send 'combo 8 2'
sleep 0.3
send 'combo 9 49'
sleep 1.8
send 'type nytt' 'key 28 1 0' 'key 28 0 0'
finish_case
APP=$PLAIN_APP
unset ASAN_OPTIONS

# 26. Stängningsbekräftelse: Esc avbryter, Retur stänger.
start_case closeconfirm 2600 -e sh
sleep 1.0
send 'type sleep 30' 'key 28 1 0' 'key 28 0 0'
sleep 0.4
send 'combo 5 17'
sleep 0.4
send 'key 1 1 0' 'key 1 0 0'
sleep 0.3
if ! kill -0 "$APP_PID" 2>/dev/null; then
    fail "closeconfirm: fönstret stängdes trots Esc"
fi
finish_case

# 26b. Stängningsbekräftelse: Retur stänger fönstret.
start_case closeok 2800 -e sh
sleep 1.0
send 'type sleep 30' 'key 28 1 0' 'key 28 0 0'
sleep 0.3
send 'combo 5 19'
sleep 0.2
send 'key 105 1 8' 'key 105 0 8' 'key 0 0 0'
sleep 0.2
send 'combo 5 17'
sleep 0.3
send 'key 28 1 0' 'key 28 0 0'
sleep 0.3
finish_case

# 26c. Stängningsbekräftelse: en upptagen bakgrundspanel stoppar stängning av fliken.
start_case closetabbg 3200 -e sh
sleep 1.0
send 'type sleep 30' 'key 28 1 0' 'key 28 0 0'
sleep 0.3
send 'combo 5 19'
sleep 0.4
send 'combo 5 45'
sleep 0.3
if ! kill -0 "$APP_PID" 2>/dev/null; then
    fail "closetabbg: fliken stängdes trots upptagen bakgrundspanel"
fi
send 'key 1 1 0' 'key 1 0 0'
sleep 0.2
if ! kill -0 "$APP_PID" 2>/dev/null; then
    fail "closetabbg: fönstret stängdes trots Esc"
fi
finish_case

# 27. Panelkontroll: dela, ändra storlek, maximera och jämna ut.
start_case pane 3200 -e sh
sleep 1.0
send 'combo 5 19'
sleep 0.3
send 'key 106 1 9' 'key 106 0 9'
sleep 0.2
send 'key 108 1 9' 'key 108 0 9'
sleep 0.2
send 'key 44 1 9' 'key 44 0 9'
sleep 0.3
send 'key 44 1 9' 'key 44 0 9'
sleep 0.2
send 'key 18 1 9' 'key 18 0 9'
sleep 0.3
finish_case

# 28. Fliköverflöd: många flikar rullar i flikraden.
start_case tabsoverflow 5000 -e sh
sleep 1.0
for _ in $(seq 1 20); do
    send 'combo 5 20'
    sleep 0.1
done
sleep 0.3
send 'move 300 15' 'scroll -2'
sleep 0.3
finish_case

# 29. Beständiga sessioner: nya flikar och paneler följer med efter stäng och attach.
# Riktiga LightTerm-fönster mot wl_harness; servern äger alla panel-PTY:er.
SESS_STATE_DIR=$WORK/state
export XDG_STATE_HOME=$SESS_STATE_DIR
mkdir -p "$XDG_STATE_HOME"
ST=$XDG_STATE_HOME/lightterm/sessions.state
cat > "$HOME/tt.sh" <<'TT'
printf '\033]0;%s\007' "$1"
TT

SESS_PID=""
HS_PID=""
sess_start() {
    SESS_NAME=$1
    shift
    SESS_SOCK="wl-sess-$SESS_NAME-$$"
    coproc HS { "$HARNESS" "$SESS_SOCK"; }
    HS_PID=$HS_PID
    local ready=""
    read -r -t 5 ready <&${HS[0]} || true
    if [ "$ready" != "READY $SESS_SOCK" ]; then
        fail "$SESS_NAME: harness startade inte (fick: $ready)"
        return 1
    fi
    (
        WAYLAND_DISPLAY=$SESS_SOCK \
        timeout 20 "$APP" "$@" >"$WORK/$SESS_NAME.log" 2>&1
        echo $? >"$WORK/$SESS_NAME.exit"
    ) &
    SESS_PID=$!
    sleep 1.8
}

sess_send() {
    printf '%s\n' "$@" >&${HS[1]} 2>/dev/null || true
}

sess_title() {
    sess_send title
    local t=""
    read -r -t 3 t <&${HS[0]} || true
    printf '%s' "$t"
}

sess_close() {
    local name=$1
    sess_send close
    local r=""
    read -r -t 3 r <&${HS[0]} || true
    wait "$SESS_PID" 2>/dev/null || true
    local rc=""
    [ -f "$WORK/$name.exit" ] && rc=$(cat "$WORK/$name.exit")
    if [ "$rc" != "0" ]; then
        fail "$name: app avslutade med $rc"
        sed 's/^/  app: /' "$WORK/$name.log" 2>/dev/null | head -5 >&2
    fi
    sess_send quit
    wait "$HS_PID" 2>/dev/null || true
}

sess_expect() {
    local what=$1 want="title:$2 — ${EXPECTED_NAME:-LightTerm}"
    local got
    got=$(sess_title)
    if [ "$got" != "$want" ]; then
        fail "$what: väntade '$want', fick '$got'"
    else
        echo "ok: $what"
    fi
}

rm -f "$ST"
if sess_start sflow1 attach flow -e sh; then
    sess_send 'type sh $HOME/tt.sh BASEONE' 'key 28 1 0' 'key 28 0 0'
    sleep 0.6
    sess_expect "sessionflöde: flik 1" 'BASEONE'
    sess_send 'combo 5 20'
    sleep 0.6
    sess_send 'type sh $HOME/tt.sh TABTWO' 'key 28 1 0' 'key 28 0 0'
    sleep 0.6
    sess_expect "sessionflöde: ny flik" 'TABTWO'
    sess_send 'combo 5 19'
    sleep 0.6
    sess_send 'type sh $HOME/tt.sh SPLITONE' 'key 28 1 0' 'key 28 0 0'
    sleep 0.6
    sess_expect "sessionflöde: ny panel" 'SPLITONE'
    sleep 0.4
    NS=$(grep -c '^S ' "$ST" 2>/dev/null || true)
    NL=$(grep -c '^L flow ' "$ST" 2>/dev/null || true)
    [ "$NS" = "3" ] && echo "ok: sessionflöde: 3 paneler i tillståndet" || fail "sessionflöde: väntade 3 paneler, fick $NS"
    [ "$NL" = "1" ] && echo "ok: sessionflöde: layout sparas" || fail "sessionflöde: layout saknas i tillståndet"
    PIDS=$(grep '^S ' "$ST" | awk '{print $4}' | tr '\n' ' ')
    sess_close sflow1
    sleep 0.3
    NS=$(grep -c '^S ' "$ST" 2>/dev/null || true)
    PIDS2=$(grep '^S ' "$ST" | awk '{print $4}' | tr '\n' ' ')
    [ "$NS" = "3" ] && [ "$PIDS2" = "$PIDS" ] && echo "ok: sessionflöde: stängning behåller panelerna" || \
        fail "sessionflöde: stängning ändrade tillståndet ($NS paneler)"
    if sess_start sflow2 attach flow -e sh; then
        sess_expect "attach: aktiv panel" 'SPLITONE'
        sess_send 'combo 4 104'
        sleep 0.5
        sess_expect "attach: flik 1" 'BASEONE'
        sess_send 'combo 4 109'
        sleep 0.5
        sess_expect "attach: flik 2" 'SPLITONE'
        sess_send 'click 1 150 150'
        sleep 0.5
        sess_expect "attach: delad panel" 'TABTWO'
        sess_send 'type sh $HOME/tt.sh RESTORED' 'key 28 1 0' 'key 28 0 0'
        sleep 0.6
        sess_expect "attach: skalet lever" 'RESTORED'
        sess_close sflow2
        # 29b. Serveravslut: tillståndet får inte skrivas över av misstag.
        BEFORE=$(cat "$ST" 2>/dev/null)
        rm -f "$XDG_RUNTIME_DIR"/lightterm-session-*.sock
        sleep 2.2
        AFTER=$(cat "$ST" 2>/dev/null)
        [ -n "$BEFORE" ] && [ "$AFTER" = "$BEFORE" ] && echo "ok: serveravslut behåller tillståndet" || \
            fail "serveravslut: tillståndet ändrades"
        if sess_start sflow3 attach flow; then
            sess_send 'type sh $HOME/tt.sh NEW1' 'key 28 1 0' 'key 28 0 0'
            sleep 0.7
            sess_expect "återställning: aktiv panel" 'NEW1'
            sess_send 'combo 4 104'
            sleep 0.5
            sess_send 'type sh $HOME/tt.sh NEW2' 'key 28 1 0' 'key 28 0 0'
            sleep 0.7
            sess_expect "återställning: flik 1" 'NEW2'
            sess_send 'combo 4 109'
            sleep 0.5
            sess_expect "återställning: flik 2" 'NEW1'
            sess_send 'click 1 600 150'
            sleep 0.5
            sess_expect "återställning: höger panel" '~'
            sess_send 'type sh $HOME/tt.sh NEW3' 'key 28 1 0' 'key 28 0 0'
            sleep 0.7
            sess_expect "återställning: höger skal" 'NEW3'
            NS=$(grep -c '^S ' "$ST" 2>/dev/null || true)
            [ "$NS" = "3" ] && echo "ok: återställning: 3 paneler" || fail "återställning: väntade 3 paneler, fick $NS"
            sess_close sflow3
        fi
        "$APP" kill flow >/dev/null 2>&1 && echo "ok: sessionflöde: kill" || fail "sessionflöde: kill"
    fi
fi

# Session commands utan kompositör (kräver ingen Wayland-skärm)
SOUT=$("$APP" sessions 2>/dev/null)
case "$SOUT" in *"No sessions"*) echo "ok: wl sessions utan server" ;; *) fail "wl sessions utan server: $SOUT" ;; esac
WAYLAND_DISPLAY= "$APP" attach wl-smoke >/dev/null 2>&1 || true
sleep 0.3
WSO=$(stat -c '%a' "$XDG_RUNTIME_DIR"/lightterm-session-*.sock 2>/dev/null | head -n1)
[ "$WSO" = "600" ] && echo "ok: wl sessionssocket 0600" || fail "wl sessionssocket rättighet: $WSO"
(printf 'echo WL_SMOKE_OK\n'; sleep 0.4) |
    timeout 2 "$APP" --session-bridge wl-smoke >"$WORK/sess.out" 2>&1 || true
grep -aq "WL_SMOKE_OK" "$WORK/sess.out" && echo "ok: wl session bridge" || fail "wl session bridge"
"$APP" sessions 2>/dev/null | grep -q "wl-smoke" && echo "ok: wl sessions listar" || fail "wl sessions listar inte"
"$APP" kill wl-smoke >/dev/null 2>&1 && echo "ok: wl kill" || fail "wl kill"

if [ "$FAILS" -gt 0 ]; then
    echo "$FAILS fel" >&2
    exit 1
fi
echo "Alla Wayland-röktester gick igenom."
