#!/usr/bin/env bash
# Builds the Toolbox's kit folder for a play bundle from opengw/kit, checks it and writes its manifest. See make-kit.md.
# Usage: make-kit.sh <out dir> (--gmod <dir with gMod.dll, LICENSE, SOURCE.txt> | --no-gmod) [--src <kit source dir>] [--kind <name>]...
set -u
export LC_ALL=C
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
src=$root/opengw/kit
out="" gmod="" no_gmod=0
kinds=()

usage() {
    sed -n '2,3s/^# //p' "${BASH_SOURCE[0]}" >&2
    exit 2
}
die() {
    echo "make-kit: REFUSED: $*" >&2
    exit 1
}

while [ $# -gt 0 ]; do
    case "$1" in
        --gmod) [ $# -ge 2 ] || usage; gmod=$2; shift 2 ;;
        --no-gmod) no_gmod=1; shift ;;
        --src) [ $# -ge 2 ] || usage; src=$2; shift 2 ;;
        --kind) [ $# -ge 2 ] || usage; kinds+=(--kind "$2"); shift 2 ;;
        -*) usage ;;
        *) [ -z "$out" ] || usage; out=$1; shift ;;
    esac
done
[ -n "$out" ] || usage
[ -n "$gmod" ] && [ $no_gmod = 1 ] && die "--gmod and --no-gmod together: choose one"
[ -n "$gmod" ] || [ $no_gmod = 1 ] || die "choose: --gmod <dir with gMod.dll, LICENSE, SOURCE.txt> to ship texture packs, or --no-gmod for a kit without them"
[ -d "$src" ] && [ ! -L "$src" ] || die "no kit source folder $src"
if [ -e "$out" ] || [ -L "$out" ]; then
    [ -d "$out" ] && [ ! -L "$out" ] || die "$out exists and is not a folder"
    [ -z "$(ls -A "$out")" ] || die "$out exists and is not empty"
fi

# gMod is not ours (GPL-3.0): only its own unmodified release goes in, from outside the repo, with its licence and where its source is.
for name in gMod.dll LICENSE SOURCE.txt; do
    [ -z "$(find "$src" -ipath "$src/gmod/$name" -print -quit)" ] || die "$src/gmod/$name: gMod's files do not live in the kit source (give them with --gmod)"
done
if [ -n "$gmod" ]; then
    for name in gMod.dll LICENSE SOURCE.txt; do
        [ -f "$gmod/$name" ] && [ ! -L "$gmod/$name" ] || die "--gmod $gmod has no $name (a regular file)"
    done
    want=$(sed -n 's/^sha256:[[:space:]]*\([0-9a-fA-F]\{64\}\)[[:space:]]*$/\1/p' "$gmod/SOURCE.txt" | tr A-F a-f)
    [ "$(printf '%s\n' "$want" | grep -c .)" = 1 ] || die "$gmod/SOURCE.txt has no single 'sha256: <64 hex>' line"
    have=$(sha256sum "$gmod/gMod.dll" | cut -d' ' -f1)
    [ "$have" = "$want" ] || die "gMod.dll is $have, SOURCE.txt says $want: not the release it names"
    title=$(grep -m2 '[^[:space:]]' "$gmod/LICENSE" | tr -s ' \t\r' ' ' | sed 's/^ //; s/ $//' | tr '\n' '|')
    case "$title" in
        "GNU GENERAL PUBLIC LICENSE|Version 3, "*) ;;
        *) die "$gmod/LICENSE does not start with the GPL-3.0 title (GNU GENERAL PUBLIC LICENSE, Version 3)" ;;
    esac
fi

# The copy: regular files only (a symbolic link is never followed), nothing hidden, no editor backups.
kit=$out/kit
mkdir -p "$kit" || die "cannot make $kit"
copied=0
while IFS= read -r -d '' rel; do
    mkdir -p "$kit/$(dirname "$rel")" && cp --no-dereference --preserve=timestamps "$src/$rel" "$kit/$rel" && chmod 644 "$kit/$rel" || die "cannot copy $rel"
    copied=$((copied + 1))
done < <(cd "$src" && find . -name '.*' ! -name . -prune -o -type f \
    ! -name '*~' ! -name '*.bak' ! -name '*.orig' ! -name '*.rej' ! -name '*.swp' ! -name '*.swo' ! -name '*.tmp' ! -name '#*#' ! -name 'Thumbs.db' ! -name 'desktop.ini' \
    -printf '%P\0' | sort -z)
while IFS= read -r -d '' rel; do
    echo "make-kit: left out $rel"
done < <(cd "$src" && find . -mindepth 1 \( -name '.*' -prune -o ! -type d \) \
    \( -name '.*' -o ! -type f -o -name '*~' -o -name '*.bak' -o -name '*.orig' -o -name '*.rej' -o -name '*.swp' -o -name '*.swo' -o -name '*.tmp' -o -name '#*#' -o -name 'Thumbs.db' -o -name 'desktop.ini' \) \
    -printf '%P\0' | sort -z)
echo "make-kit: $copied files from $src"

drop=()
if [ -n "$gmod" ]; then
    mkdir -p "$kit/gmod" || die "cannot make $kit/gmod"
    for name in gMod.dll LICENSE SOURCE.txt; do
        cp --preserve=timestamps "$gmod/$name" "$kit/gmod/$name" && chmod 644 "$kit/gmod/$name" || die "cannot copy $name"
    done
    echo "make-kit: gMod.dll $have with its LICENSE and SOURCE.txt, from $gmod"
    ls "$kit/gmod" | grep -qi '\.zip$' || echo "make-kit: note: gMod is in but the kit source has no pack .zip under gmod/"
else
    drop=(--drop-packs)
    echo "make-kit: --no-gmod: no gMod.dll; any pack .zip is checked, then left out (useless without the DLL)"
fi

if ! python3 -I "$here/kitcheck.py" "$kit" --source "$root/GWToolboxdll/OpenGW" "${kinds[@]}" "${drop[@]}"; then
    echo "make-kit: FAILED: the kit in $kit does not pass (left as it is; clear $out before the next run)" >&2
    exit 1
fi

# The manifest: sha256, size, path for every file but itself, by path.
manifest=$kit/MANIFEST.txt
(cd "$kit" && find . -type f ! -path ./MANIFEST.txt -printf '%P\0' | sort -z | while IFS= read -r -d '' rel; do
    printf '%s  %s  %s\n' "$(sha256sum "$rel" | cut -d' ' -f1)" "$(stat -c %s "$rel")" "$rel"
done) > "$manifest" || die "cannot write $manifest"
bytes=$(awk '{ n += $2 } END { print n + 0 }' "$manifest")
echo "make-kit: $kit: $(wc -l < "$manifest") files, $bytes bytes ($(awk -v b="$bytes" 'BEGIN { printf "%.2f", b / 1048576 }') MB), gMod $([ -n "$gmod" ] && echo in || echo out)"
echo "make-kit: MANIFEST.txt sha256 $(sha256sum "$manifest" | cut -d' ' -f1)"
