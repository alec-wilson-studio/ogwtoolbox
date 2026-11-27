#!/usr/bin/env bash
# opengw/tools/make-kit.sh: the real kit builds, and kits with a fault in them do not. Usage: make_kit_test.sh <work dir>
# (run.sh gives a folder under its own $tmp, which it clears; this script deletes nothing).
set -u
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "$here/../.." && pwd)
make=$root/opengw/tools/make-kit.sh
work=${1:-}
[ -n "$work" ] || { work=$(mktemp -d); echo "work dir $work (left for you to look at)"; }
mkdir -p "$work" || exit 1
rc=0

echo "== make-kit: the real opengw/kit, --no-gmod"
if bash "$make" "$work/real" --no-gmod > "$work/real.out" 2>&1; then
    tail -n 2 "$work/real.out"
    [ -s "$work/real/kit/MANIFEST.txt" ] && [ -f "$work/real/kit/reel.txt" ] || { echo "FAIL: no manifest or no reel.txt in the built kit"; rc=1; }
    [ -z "$(find "$work/real/kit" -iname '*.zip' -o -iname 'gMod.dll')" ] || { echo "FAIL: --no-gmod left a pack or the DLL in"; rc=1; }
    (cd "$work/real/kit" && LC_ALL=C awk '{ h = $1; sub(/^[^ ]+  [^ ]+  /, ""); print h "  " $0 }' MANIFEST.txt | sha256sum -c --quiet) || { echo "FAIL: the manifest does not match the files"; rc=1; }
else
    cat "$work/real.out"; echo "FAIL: the real kit did not build"; rc=1
fi

echo "== make-kit: an out dir that is not empty, and no choice about gMod (must each be refused)"
if bash "$make" "$work/real" --no-gmod > "$work/again.out" 2>&1; then echo "FAIL: built into a folder that was not empty"; rc=1; else grep 'not empty' "$work/again.out" || rc=1; fi
if bash "$make" "$work/nochoice" > "$work/nochoice.out" 2>&1; then echo "FAIL: built with no choice about gMod"; rc=1; else grep 'choose' "$work/nochoice.out" || rc=1; fi

# A mutant is the real kit source with one fault; the build must fail and name the fault.
mutant() { # <name> <the words the failure must have>
    if bash "$make" "$work/out-$1" --no-gmod --src "$work/src-$1" > "$work/$1.out" 2>&1; then
        echo "MUTANT SURVIVED"; rc=1
    elif grep -e "$2" "$work/$1.out"; then
        echo "mutant red, as it must be"
    else
        cat "$work/$1.out"; echo "MUTANT RED FOR ANOTHER REASON (wanted: $2)"; rc=1
    fi
}

echo "== make-kit, mutant: a reel line with an unknown kind (must FAIL)"
cp -r "$root/opengw/kit" "$work/src-kind"
echo '70|tosat|label=Skill learned|title=Sever Artery' >> "$work/src-kind/reel.txt"
mutant kind "unknown kind 'tosat'"

echo "== make-kit, mutant: a cue naming a file that is not there (must FAIL)"
cp -r "$root/opengw/kit" "$work/src-file"
echo '70|image|file=img/no-such-picture.png|hold=2' >> "$work/src-file/reel.txt"
mutant file 'file=img/no-such-picture.png is not in the kit'

echo "== make-kit, mutant: a pack zip with a stray file name (must FAIL, with --no-gmod too)"
cp -r "$root/opengw/kit" "$work/src-pack"
mkdir -p "$work/src-pack/gmod"
python3 -I -c 'import sys, zipfile
with zipfile.ZipFile(sys.argv[1], "w") as z:
    z.writestr("GW.EXE_0x1B9D6483.dds", b"DDS ")
    z.writestr("notes.txt", b"not a texture")' "$work/src-pack/gmod/mutant-pack.zip"
mutant pack "stray entry 'notes.txt'"

echo "== make-kit: a link, a hidden file and an editor backup in the source stay out"
cp -r "$root/opengw/kit" "$work/src-junk"
ln -s /etc/hostname "$work/src-junk/img/link.png"
echo x > "$work/src-junk/.hidden"; echo x > "$work/src-junk/reel.txt~"
if bash "$make" "$work/out-junk" --no-gmod --src "$work/src-junk" > "$work/junk.out" 2>&1 && [ "$(grep -c '^make-kit: left out ' "$work/junk.out")" = 3 ] &&
    [ ! -e "$work/out-junk/kit/img/link.png" ] && [ ! -e "$work/out-junk/kit/.hidden" ] && [ ! -e "$work/out-junk/kit/reel.txt~" ] &&
    cmp -s "$work/real/kit/MANIFEST.txt" "$work/out-junk/kit/MANIFEST.txt"; then
    echo "left out, and the kit is the same as the real one"
else
    cat "$work/junk.out"; echo "FAIL: the junk got in, or the build failed"; rc=1
fi

echo "== make-kit: a gMod.dll that is not the one SOURCE.txt names (must be refused)"
mkdir -p "$work/gmod"
echo "not the release" > "$work/gmod/gMod.dll"
printf 'sha256: %064d\n' 0 > "$work/gmod/SOURCE.txt"
printf '                    GNU GENERAL PUBLIC LICENSE\n                       Version 3, 29 June 2007\n' > "$work/gmod/LICENSE"
if bash "$make" "$work/out-gmod" --gmod "$work/gmod" > "$work/gmod.out" 2>&1; then echo "FAIL: took a DLL with the wrong hash"; rc=1; else grep 'not the release' "$work/gmod.out" || rc=1; fi

echo "== make-kit: $([ $rc = 0 ] && echo PASS || echo FAIL)"
exit $rc
