#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Inspect the actual release archives. No root privileges or display needed.
set -euo pipefail
version=${1:?upstream version}
suffix=${2:?Debian version and architecture}
dist=${3:-dist}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export LC_ALL=C HOME=$work/home XDG_CONFIG_HOME=$work/conf XDG_STATE_HOME=$work/state
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_STATE_HOME"

(cd "$dist" && sha256sum --check SHA256SUMS)
for pkg in lightterm lightterm-blood; do
    file="$dist/${pkg}_$suffix.deb"
    [[ $(dpkg-deb -f "$file" Package) == "$pkg" ]]
    [[ $(dpkg-deb -f "$file" Version) == "${suffix%_*}" ]]
    [[ $(dpkg-deb -f "$file" Architecture) == "${suffix##*_}" ]]
    root=$work/$pkg
    dpkg-deb -R "$file" "$root"
    (cd "$root" && md5sum --quiet --check DEBIAN/md5sums)
    (cd "$root" && find usr ! -type d -print | sort > "$work/$pkg.files")
    test -x "$root/usr/bin/$pkg"
    test -r "$root/usr/share/icons/hicolor/scalable/apps/$pkg.svg"
    gzip -t "$root/usr/share/man/man1/$pkg.1.gz"
    TERMINFO="$root/usr/share/terminfo" infocmp "$pkg-256color" > /dev/null
    for bin in "$root"/usr/bin/*; do
        deps=$(ldd "$bin")
        if [[ "$deps" == *"not found"* || "$deps" == *libblood* ]]; then
            echo "Unexpected dependency for $bin" >&2
            exit 1
        fi
    done
done
conflicts=$(comm -12 "$work/lightterm.files" "$work/lightterm-blood.files")
if [[ -n $conflicts ]]; then
    printf 'Conflicting package paths\n%s\n' "$conflicts" >&2
    exit 1
fi

for backend in wayland x11; do
    [[ $("$work/lightterm/usr/bin/lightterm" --backend="$backend" -V) == "LightTerm $version" ]]
done
test -s "$work/lightterm-blood/usr/share/doc/lightterm-blood/blood/LICENSE"
bash tests/blood-cli.sh "$work/lightterm-blood/usr/bin/lightterm-blood" "$version"
echo "Debian packages OK"
