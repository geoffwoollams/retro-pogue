#!/bin/bash
# Print the licences of everything linked into retro-pogue or built into it: a release's THIRD-PARTY.
# usage: scripts/licences.sh TAG [FOLDER...]    after scripts/build.sh, of build/release and build/release-aarch64 or of others
# Fails if one is missing. Adding a library: a line that shows its licence below, and its files in "known".
set -euo pipefail
cd "$(dirname "$0")/.."
tag=$1; shift
[ $# -gt 0 ] || set -- build/release build/release-aarch64
mesen=upstream/mesen ares=upstream/ares rdp=upstream/ares/ares/n64/vulkan/parallel-rdp
show() {
    local text; text=$(cat)
    [ -n "$text" ] || { echo "nothing to show for $1" >&2; exit 1; }
    printf '\n======== %s\n\n%s\n' "$1" "$text"
}
comment() { awk '/\/\*/ {on = 1} on {print} /\*\// {if (on) exit}' "$1"; } # a file's first comment
# (one container for all that is asked of it)
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT
docker run --rm --init --network none -u "$(id -u):$(id -g)" -v "$PWD:$PWD:ro" -v "$work:/work" -w "$PWD" retro-pogue-build sh -ec '
    cat /usr/share/doc/libstdc++-11-dev/copyright > /work/libstdc++ && for each; do ninja -C "$each" -t deps; done > /work/deps' sh "$@"

echo "What is in retro-pogue besides its own code, and the licences it comes under. retro-pogue is under the GNU General Public
License, version 3 or later (LICENSE), as are MesenCE and bsnes, two of the programs it is built around. Its own work has an attribution that must be
kept (NOTICE). The source of all of it, as it is built here, is retro-pogue-source.tar.xz in the same release, and
https://github.com/geoffwoollams/retro-pogue at $tag.

There are no games and no BIOS in it."
show "mGBA, by Jeffrey Pfau and others (https://mgba.io): LICENSE" < upstream/mgba/LICENSE
show "inih, in mGBA: LICENSE.txt" < upstream/mgba/src/third-party/inih/LICENSE.txt
echo "Copyright (c) 2016 taizou, under the licence of mGBA" | show "Cartridges of Vast Fame, in mGBA: vfame.c, unlicensed.h"
echo "By Pokefan531 and hunterk, in the public domain" | show "gba-color, after which the handheld screen has its colours"
sed -n 1,2p upstream/mgba/src/util/hash.c | show "MurmurHash3, in mGBA: hash.c"
printf '\n======== MesenCE\n\nBy Sour and the others who have worked on Mesen, https://github.com/nesdev-org/MesenCE, under the GNU General Public License,
version 3 or later (LICENSE).\n'
sed -n '/^\/\/ Licensed under the MIT/,/^$/p' $mesen/Utilities/magic_enum.hpp | show "magic_enum, in MesenCE: magic_enum.hpp"
{ echo "Copyright (c) 2011-2016 Stephan Brumme, https://create.stephan-brumme.com/crc32/"; cat scripts/licences/zlib; } | show "Crc32, in MesenCE: CRC32.cpp"
comment $mesen/Utilities/sha1.cpp | show "sha1, in MesenCE: sha1.cpp"
sed -n '/This is free and unencumbered software/,/unlicense.org/p' $mesen/Utilities/miniz.cpp | show "miniz, in MesenCE: miniz.h, miniz.cpp"
sed -n '/^This software is available under 2 licenses/,$p' $mesen/Utilities/Audio/stb_vorbis.cpp | show "stb_vorbis, in MesenCE: stb_vorbis.cpp"
sed -n '/BSD 3-Clause License/,/^$/p' $mesen/Utilities/Audio/ymfm/ymfm.h | show "ymfm, in MesenCE"
sed -n '/Library Copyright/,/\*\//p' $mesen/Utilities/Audio/blip_buf.cpp | show "blip_buf, in MesenCE: blip_buf.cpp (the licence it names is below, at pogue-overlay's COPYING.LIB)"
{ echo "Copyright (C) 2020 Mitsutaka Okazaki"; cat scripts/licences/MIT; } | show "emu2413, in MesenCE: emu2413.cpp"
echo "By Igor Pavlov, in the public domain" | show "LZMA SDK, in MesenCE: SevenZip"
comment $mesen/Core/SNES/Coprocessors/SDD1/Sdd1Decomp.cpp | show "S-DD1 decompressor, in MesenCE: Sdd1Decomp.cpp"
show "bsnes: LICENSE.txt" < upstream/bsnes/LICENSE.txt
grep -rhE '^//.*Copyright' upstream/bsnes/bsnes/sfc/coprocessor | sort -u | show "The chips of bsnes, under its licence: dsp4emu.c, st0010/opcodes.cpp"
show "ares, by the ares team and Near (https://ares-emu.net): LICENSE" < $ares/LICENSE
show "paraLLEl-RDP, in ares: LICENSE" < $rdp/LICENSE
tail -24 $rdp/volk/volk.h | show "volk, in ares: volk.h, volk.c"
{ grep -m 1 Copyright $rdp/vulkan-headers/include/vulkan/vulkan_core.h; cat scripts/licences/Apache-2.0; } | show "Vulkan headers, in ares: vulkan_core.h"
show "SLJIT, in ares: LICENSE" < $ares/thirdparty/sljit/LICENSE
{ grep -h Copyright $ares/thirdparty/qon/*.h; cat scripts/licences/MIT; } | show "QOI2 and QON, in ares: qoi2.h, qon.h"
comment $ares/thirdparty/xxhash.h | show "xxHash, in ares: xxhash.h"
sed -n '4,/\*\//p' $ares/thirdparty/sse2neon.h | show "sse2neon, in ares (only in the program for ARM64): sse2neon.h"
scripts/sdl-licences.sh upstream/SDL3
show "pogue-overlay: THIRD-PARTY.md" < upstream/pogue-overlay/THIRD-PARTY.md
show "pogue-overlay: COPYING.LIB" < upstream/pogue-overlay/COPYING.LIB
show "pogue-overlay: NOTICE" < upstream/pogue-overlay/NOTICE
show "The Noto fonts, in pogue-overlay: OFL.txt" < upstream/pogue-overlay/core/fonts/OFL.txt
show "libstdc++: copyright" < "$work/libstdc++"

# every file in the build that speaks of a licence of its own is one of those above
known='/mgba/src/third-party/inih/|/mgba/src/util/hash\.c$|/gba/cart/(vfame\.c|unlicensed\.h)$|/dsp4emu\.[ch]$|/st0010/opcodes\.cpp$|/mesen/SevenZip/|/(magic_enum\.hpp|CRC32\.cpp|sha1\.(cpp|h)|miniz\.(h|cpp)|stb_vorbis\.(cpp|h)|blip_buf\.(cpp|h)|emu2413\.(cpp|h)|Sdd1Decomp\.(h|cpp))$|/ymfm/|/parallel-rdp/|/sljit/|/qon/|/(xxhash|sse2neon)\.h$'
used=$(grep -oP '^ .*build/cores/\S+' "$work/deps" | grep -oP 'build/cores/.*' | sort -u | while read -r each; do [ ! -e "$each" ] || echo "$each"; done)
[ -n "$used" ]
strange=$(xargs -d '\n' grep -lE 'Copyright|SPDX-License|[Pp]ublic domain|[Ll]icensed under|LICENSE' <<< "$used" | { grep -vE "$known" || true; } |
    while read -r each; do [[ $each == */mgba/* ]] && [ -z "$(grep Copyright "$each" | grep -v "Jeffrey Pfau")" ] || echo "$each"; done)
for each in $strange; do
    # (words that aren't about the file)
    case $each in */mesen/Core/*|*/ares/ares/ares/ares.hpp|*/mia/medium/*|*/transfer-pak.cpp|*/nall/nall/*) grep -qE 'Copyright \(|SPDX' "$each" || continue ;; esac
    echo "no licence listed for $each" >&2; exit 1
done
# pogue-overlay has the crates' licences
for c in upstream/crates/*/; do
    c=$(basename "$c")
    grep -qF "| ${c%-*} | ${c##*-} |" upstream/pogue-overlay/THIRD-PARTY.md || { echo "no licence listed for the crate $c" >&2; exit 1; }
done
if grep -rIlE 'CC[- ]BY-NC|NonCommercial' upstream >&2; then echo "code under a licence the GPL doesn't allow" >&2; exit 1; fi
