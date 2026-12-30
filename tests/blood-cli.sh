#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Exercise the launcher and installed binaries without a display or a session.
set -euo pipefail

app=${1:?path to lightterm-blood}
version=${2:?expected version}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export HOME=$work/home XDG_CONFIG_HOME=$work/config XDG_STATE_HOME=$work/state
export XDG_RUNTIME_DIR=$work/run LC_ALL=C
mkdir -m 700 "$HOME" "$XDG_CONFIG_HOME" "$XDG_STATE_HOME" "$XDG_RUNTIME_DIR"

for backend in x11 wayland; do
    [[ $("$app" --backend="$backend" --version) == "LightTerm Blood $version" ]]
    "$app" --backend "$backend" -h | grep -q 'lightterm-blood'
done

# A separate integration path must not delete the other edition's lines.
printf '%s\n' '[ -n "$LIGHTTERM" ] && . /usr/share/lightterm/lightterm-integration.bash' > "$HOME/.bashrc"
printf '#%05000d\n' 1 >> "$HOME/.bashrc"
cp "$HOME/.bashrc" "$work/original"
for _ in 1 2; do
    "$app" --backend x11 --install-integration bash <<< 'y' > /dev/null
done
[[ $(grep -c '/share/lightterm-blood/lightterm-integration.bash' "$HOME/.bashrc") == 1 ]]
"$app" --backend x11 --remove-integration bash > /dev/null
cmp "$work/original" "$HOME/.bashrc"

# Replace just the siblings in a private directory. Keep exact argv bytes,
# including empty words, shell metacharacters and command-local --backend.
cp "$app" "$work/lightterm-blood"
app=$work/lightterm-blood
for backend in x11 wayland; do
    cat > "$app-$backend" <<'STUB'
#!/usr/bin/env bash
printf '%s\0' "${0##*-}" "$@"
STUB
    chmod +x "$app-$backend"
done

check_launch() {
    local display=$1 backend=$2 separator=$3
    shift 3
    local args=("$separator" "sh" "-c" "a b" "" '*' '$HOME' '--backend=wayland' $'a\xff')
    printf '%s\0' "$backend" -d '/a b' "${args[@]}" > "$work/expected"
    WAYLAND_DISPLAY=$display "$app" -d '/a b' "$@" "${args[@]}" > "$work/actual"
    cmp "$work/expected" "$work/actual"
}
check_launch '' x11 -e
check_launch wl wayland --execute
check_launch wl x11 -- --backend=x11
check_launch '' wayland -e --backend wayland

check_exit() {
    local expected=$1 status=0
    shift
    "$app" "$@" >/dev/null 2>&1 || status=$?
    [[ $status == "$expected" ]]
}
check_exit 2 --backend
check_exit 2 --backend none
check_exit 2 --backend=
mv "$app-wayland" "$work/disabled"
check_launch wl x11 -e
check_exit 127 --backend wayland -V
echo "LightTerm Blood $version CLI OK"
