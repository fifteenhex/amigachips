#!/bin/sh
#
# census.sh - how many of these chips does the EMULATOR build?
#
# THE QUESTION `make survey` DOES NOT ANSWER. That one counts what
# this library compiles, which flatters the answer: a model can be in
# libamigachips.a and be reachable from no device at all. The only
# honest measure is to run qemu-amiga and ask it.
#
# So every shim notes the model it constructs (amigachips_models.h),
# a host that sets AMIGACHIPS_TRACE gets the list when it exits, and
# this runs every machine with every switch and unions the results
# against the models this Makefile builds. What it prints is measured,
# including the gap.
#
#   ./census.sh [qemu-dir] [asset-dir]
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 amigachips contributors

set -e
cd "$(dirname "$0")"

QEMU_DIR=${1:-/workspace/src/qemu-amiga}
ASSETS=${2:-$QEMU_DIR/_amiga_assets}
QEMU=$QEMU_DIR/build/qemu-system-m68k
SECS=${CENSUS_SECONDS:-8}
OUT=$(mktemp -d /tmp/amigachips-census.XXXXXX)
TRACE=$OUT/seen.txt
: > "$TRACE"
# THE WHOLE-CHIP SWITCHES TAKE A FILE: AGNUS_CHIP, DENISE_CHIP and
# PAULA_CHIP (and the *_PINS that imply them) are also where qemu-amiga
# writes the chip-against-blocks comparison. Set to 1 they wrote it to a
# file called "1" in this directory, which got committed here and in
# qemu-amiga before anybody noticed.
CK=$OUT/chip-check.txt

# every switch this tree has, so a run reaches the models behind them
ALL="CIA_PINS=1 KBD_PINS=1 GARY_PINS=1 MOBO_PINS=1 BRIDGETTE_PINS=1 \
     AMBER_PINS=1 BUSTER_PINS=1 GAYLE_PINS=1 DMAC_PINS=1 BUDGIE_PINS=1 \
     PAULA_PINS=$CK DENISE_PINS=$CK AGNUS_PINS=$CK AKIKO_PINS=1 \
     AKIKO_BLOCKS=1 AKIKO_I2S=1 BUDGIE_XBUS=1 BUDGIE_CLOCKS=1"

run() {
    mach=$1
    rom=$2
    shift 2
    printf '  %-28s' "$mach $*"
    if [ ! -f "$ASSETS/$rom" ]; then
        echo "SKIPPED (no $rom)"
        return
    fi
    AMIGACHIPS_TRACE=$TRACE env "$@" timeout "$SECS" "$QEMU" \
        -M "$mach" -bios "$ASSETS/$rom" -L "$ASSETS" -display none \
        $EXTRA >/dev/null 2>&1 || true
    echo "done"
}

echo "running qemu-amiga over every machine, ${SECS}s each"

# EVERY MACHINE, not a sample. Which part a device builds is the
# machine's business -- an OCS beam on an A1000 and an ECS one on an
# A600, a Fat Agnus here and an Alice there -- so a census that ran
# three machines would report the other parts as unreachable and be
# wrong about every one of them.
MACHINES="a1000:kick13.rom \
          a500:kick31_a500.rom \
          a500plus:kick204_a500plus.rom \
          a600:kick205_a600.rom \
          a1200:kick31_a1200.rom \
          a2000:kick31_a500.rom \
          a3000:kick31_a3000.rom \
          a4000:kick31_a4000.rom \
          a4000t:kick31_a4000t.rom \
          cd32:kick31_cd32.rom"

EXTRA=""
# the default paths: the blocks and the cores
for mr in $MACHINES; do
    run "${mr%%:*}" "${mr##*:}"
done

# ...the whole chips, which are a switch and are the machine's part
for mr in $MACHINES; do
    run "${mr%%:*}" "${mr##*:}" AGNUS_CHIP=$CK DENISE_CHIP=$CK PAULA_CHIP=$CK
done

# ...and the parts in their sockets
# shellcheck disable=SC2086
for mr in $MACHINES; do
    run "${mr%%:*}" "${mr##*:}" $ALL
done

# the A2091 is a card and needs a drive to exist at all
if [ -f "$ASSETS/scsi.img" ]; then
    EXTRA="-drive file=$ASSETS/scsi.img,if=scsi,format=raw"
else
    dd if=/dev/zero of="$OUT/scsi.img" bs=1M count=4 2>/dev/null
    EXTRA="-drive file=$OUT/scsi.img,if=scsi,format=raw"
fi
run a2000 kick31_a500.rom
# shellcheck disable=SC2086
run a2000 kick31_a500.rom $ALL
run a3000 kick31_a3000.rom
EXTRA=""

# ...AND THE PART THE CLASS DOES NOT DECLARE. A Fat Agnus is in no
# machine's class here -- the A1000 is the original 8367 and
# everything later is ECS or Alice -- so the only way to reach that
# package is to say so, which an Amiga machine now takes as an
# option. An A500 rev 5 really did have one.
# shellcheck disable=SC2086
run "a500,agnus-id=0,denise-id=0xff" kick31_a500.rom $ALL

sort -u "$TRACE" > "$OUT/seen-uniq.txt"

python3 - "$OUT/seen-uniq.txt" <<'PY'
import subprocess, sys

seen = set(open(sys.argv[1]).read().split())


def mk(name):
    return subprocess.run(["make", "-s", "print-" + name],
                          capture_output=True, text=True,
                          check=True).stdout.split()


models = mk("MODELS_L")
want = {}
for m in models:
    pfx = mk("PFX_" + m)
    want[pfx[0] if pfx else "V" + mk("TOP_" + m)[0]] = m

built = sorted(c for c in want if c in seen)
missing = sorted(c for c in want if c not in seen)
extra = sorted(c for c in seen if c not in want)

print()
print("models in the library:      %d" % len(want))
print("built by qemu-amiga:        %d" % len(built))
print("in the library, never built: %d" % len(missing))
for c in missing:
    print("  NOT REACHED  %-28s (%s)" % (c, want[c]))
for c in extra:
    print("  seen but not a model of this Makefile: %s" % c)
PY
echo
echo "the raw list is in $OUT/seen-uniq.txt"
