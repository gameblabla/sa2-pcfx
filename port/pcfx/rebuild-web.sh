#!/bin/sh
# Rebuild the PC-FX port from scratch, retrain icache.ld and remake the web builder.
#
#   ./rebuild-web.sh [europe.gba usa.gba japan.gba]
#
# Without arguments, the ROMs (.gba, or the .zip holding one) come from the
# directory above the repository. SITE, JOBS, PCFX_TOOLKIT_ROOT and
# PCFX_BIOS_DIR may be set in the environment.
#
# SITE defaults to ../sa2-web beside the repository. If it is its own git
# repository, the new files are committed there and pushed.
set -eu

# Resolve ROM arguments against the caller's directory, before moving.
start=$(pwd)
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
if [ $# -eq 0 ]; then
    start=$root/..
    set -- sa2_europe.gba "Sonic Advance 2 (USA) (En,Ja,Fr,De,Es,It).zip" \
        "Sonic Advance 2 (Japan) (En,Ja,Fr,De,Es,It).zip"
fi

export PCFX_TOOLKIT_ROOT="${PCFX_TOOLKIT_ROOT:-$HOME/Documents/DEV/pcfx_toolchain}"
export PCFX_BIOS_DIR="${PCFX_BIOS_DIR:-$HOME/.mednafen/pcfx.rom}"
SITE=${SITE:-$root/../sa2-web}
JOBS=${JOBS:-$(nproc)}
[ -e "$PCFX_BIOS_DIR" ] || { echo "no BIOS at $PCFX_BIOS_DIR; set PCFX_BIOS_DIR" >&2; exit 1; }

# Check the ROMs before anything is deleted.
roms=$(mktemp -d)
trap 'rm -rf "$roms"' EXIT
n=0
for rom in "$@"; do
    case $rom in /*) ;; *) rom=$start/$rom ;; esac
    [ -f "$rom" ] || { echo "no ROM at $rom" >&2; exit 1; }
    n=$((n + 1))
    case $rom in
        *.zip) unzip -p "$rom" '*.gba' > "$roms/$n.gba" ;;
        *) cp "$rom" "$roms/$n.gba" ;;
    esac
done

cd "$here"
echo "== clean"
rm -rf build "$root/build/pcfx" "$root/build/sdl/sa2"
rm -f music/*.wav

echo "== disc"
make -j"$JOBS" cd
echo "== icache"
make icache-train
echo "== web builder (and relink with the new icache.ld)"
# Only a directory that this builder made is emptied.
[ ! -f "$SITE/site.json" ] || find "$SITE" -mindepth 1 -maxdepth 1 ! -name .git ! -name README.md -exec rm -rf {} +
set --
i=1
while [ $i -le $n ]; do set -- "$@" "$roms/$i.gba"; i=$((i + 1)); done
make web SITE="$SITE" ROMS="$*"

echo "disc: $here/build/sa2fx.cue"
echo "site: $(cd "$SITE" && pwd) (bundle: bundle.zip)"
git -C "$root" diff --stat -- port/pcfx/icache.ld

# Only a repository rooted at SITE, never one that merely contains it.
if [ -e "$SITE/.git" ]; then
    echo "== publish"
    git -C "$SITE" add -A
    git -C "$SITE" diff --cached --quiet ||
        git -C "$SITE" commit -q -m "Update the site from $(git -C "$root" rev-parse --short HEAD)"
    if [ -n "$(git -C "$SITE" remote)" ]; then
        git -C "$SITE" push -u origin HEAD
    else
        echo "not pushed: add a remote with git -C $SITE remote add origin URL"
    fi
fi
