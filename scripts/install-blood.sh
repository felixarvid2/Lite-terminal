#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Install the pinned build tool in this checkout only. An optional path to
# the unmodified upstream archive allows an offline setup.
set -euo pipefail
cd "$(dirname "$0")/.."
version=0.0.27
case "$(uname -sm)" in
    "Linux x86_64")
        platform=linux-x86_64
        sha=cf8ed8424b7a6bf28425c3464ba9f4d4c005bd0a3c424a14df612ece0e28878a ;;
    "Linux aarch64")
        platform=linux-arm64
        sha=ad4bcbe4fe12e65ca046b0d20f3ee0da6071c7149c9a466cf1626da9133971a8 ;;
    *) echo "Use a Linux x86-64 or arm64 build host." >&2; exit 1 ;;
esac
grep -Fq "toolchain: \"$version\"" blood/package.blood
dest=".deps/blood-$version"
if [[ -x "$dest/blood" ]]; then
    "$dest/blood" --version
    exit 0
fi
mkdir -p .deps
work=$(mktemp -d .deps/setup.XXXXXXXX)
trap 'rm -rf "$work"' EXIT
file="blood-$version-$platform.tar.gz"
if [[ $# == 1 ]]; then
    cp -- "$1" "$work/$file"
elif [[ $# == 0 ]]; then
    curl -fsSL --retry 3 --proto '=https' --proto-redir '=https' \
        "https://github.com/anomalyco/blood/releases/download/v$version/$file" -o "$work/$file"
else
    echo "Usage: $0 [local-archive.tar.gz]" >&2
    exit 2
fi
printf '%s  %s\n' "$sha" "$work/$file" | sha256sum --check -
mkdir "$work/toolchain"
tar -xzf "$work/$file" -C "$work/toolchain" --no-same-owner
"$work/toolchain/blood" --version
mv -T "$work/toolchain" "$dest"
