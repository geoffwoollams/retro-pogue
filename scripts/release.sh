#!/bin/bash
# Build what a retro-pogue release publishes into dist/<tag>/, and write downloads_retro.txt for it.
# usage: scripts/release.sh [--no-arm64] <tag>    on a clean checkout, tagged <tag>
# Then publish dist/<tag>/* as the GitHub release <tag> and commit downloads_retro.txt.
set -euo pipefail
cd "$(dirname "$0")/.."
arm64=1; [ "${1:-}" != --no-arm64 ] || { arm64=; shift; }
tag=$1 out=dist/$1
[ "$(git describe --tags --always --dirty)" = "$tag" ] || { echo "not a clean checkout of $tag" >&2; exit 1; }
[ -x upstream/pogue-overlay/update/release_deltas.py ] || { echo "upstream/pogue-overlay is too old: it has no update/release_deltas.py" >&2; exit 1; }
upstream/pogue-overlay/update/release_deltas.py --check || exit 1
scripts/prepare.sh
scripts/build.sh $([ -n "$arm64" ] || echo --x86_64)
# for resolving crash reports later
scripts/keep-unstripped.sh "$tag" build/release/retro-pogue=retro-pogue=dist/retro-pogue \
    ${arm64:+build/release-aarch64/retro-pogue=aarch64/retro-pogue=dist/aarch64/retro-pogue}
tests/run.sh
[ -z "$arm64" ] || tests/aarch64.sh
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work/retro-pogue"
cp LICENSE NOTICE "$work/retro-pogue/"
scripts/licences.sh "$tag" $([ -n "$arm64" ] || echo build/release) > "$work/retro-pogue/THIRD-PARTY"
pack() { tar --owner=0 --group=0 --mtime=@0 --sort=name -cJf "$@"; }
# the source as it was built, all of it: the repository has everything but the container's packages
mkdir "$work/source"
git archive --prefix="retro-pogue-$tag/" "$tag" | tar -C "$work/source" -xf -
echo "$tag" > "$work/source/retro-pogue-$tag/VERSION"
pack "$out/retro-pogue-source.tar.xz" -C "$work/source" "retro-pogue-$tag"
cp dist/retro-pogue "$work/retro-pogue/"
pack "$out/retro-pogue-x86_64.tar.xz" -C "$work/retro-pogue" .
[ -z "$arm64" ] || cp dist/aarch64/retro-pogue "$work/retro-pogue/"
[ -z "$arm64" ] || pack "$out/retro-pogue-aarch64.tar.xz" -C "$work/retro-pogue" .
entry() { echo "$1 $tag $(sha256sum "$out/$2" | cut -d' ' -f1) 0 https://github.com/geoffwoollams/retro-pogue/releases/download/$tag/$2"; }
{
    sed -n '1,/^# ---- entries/p' downloads_retro.txt
    echo
    entry runtime retro-pogue-x86_64.tar.xz
    [ -z "$arm64" ] || entry runtime/arm64 retro-pogue-aarch64.tar.xz
} > "$work/list"
# the deltas from the release before, SHA256SUMS, and the list's lines about what is in each .xz
upstream/pogue-overlay/update/release_deltas.py retro-pogue "$tag" "$out" retro-pogue-x86_64.tar.xz ${arm64:+retro-pogue-aarch64.tar.xz} --list "$work/list"
cp "$work/list" downloads_retro.txt
ls -l "$out"
