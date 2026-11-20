#!/bin/sh
#
# padcheck.sh - drive every pad layer in this repo from C.
#
# THE QUESTION THIS ANSWERS, for all of them rather than for one.
# A pad layer's whole content is its inouts, and an earlier round of
# this work concluded from a single experiment (cia8520_pins, whose
# ports read back zero) that a pad layer could not be used from C at
# all. That conclusion was wrong, and wrong in the expensive direction:
# the missing part was a DRIVER on the host's side, not anything about
# the chip. mkpinwrap.py adds one, and this script then asks every pad
# layer the same question and prints the answer per chip -- so the
# exclusion is a measurement and not a generalisation from one case.
#
# A pin that does not carry the host's value is not a failure: a chip
# driving its own output pin is doing its job. NOTHING carrying is the
# failure, and it is what driving a verilated inout directly gives.
#
#   ./padcheck.sh            every pad layer
#   ./padcheck.sh cia8520    just the ones whose name matches
#
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2026 amigachips contributors

set -e
cd "$(dirname "$0")"

RTL=../rtl
OUT=build/pins
VERILATOR=${VERILATOR:-verilator}
VROOT=$($VERILATOR --getenv VERILATOR_ROOT)
INCS=$(for d in $RTL/*/; do printf -- '-y %s -I%s ' "$d" "$d"; done)

mkdir -p $OUT

# every module in the repo whose name ends _pins, with the file it is in
LAYERS=$(grep -l '^module \w*_pins' $RTL/*/*.sv | sort)

built=0; total=0; failed=0
for f in $LAYERS; do
    top=$(sed -n 's/^module \(\w*_pins\).*/\1/p' "$f" | head -1)
    case "$1" in
    "") ;;
    *) case "$top" in *"$1"*) ;; *) continue ;; esac ;;
    esac
    total=$((total + 1))
    d=$OUT/$top
    mkdir -p "$d"

    # the wrapper, and the pin count it prints: the host has to know
    # how many pins there are before it can drive them all
    bits=$(python3 mkpinwrap.py "$f" "$top" "$d/${top}_wrap.sv")

    if ! $VERILATOR --cc -O2 --x-assign fast --x-initial fast \
         -Wno-fatal -Wno-lint -Wno-style \
         $INCS \
         --Mdir "$d" --prefix "V${top}_wrap" \
         --top-module "${top}_wrap" \
         "$d/${top}_wrap.sv" "$f" >"$d/verilate.log" 2>&1; then
        echo "  FAILED $top -- verilator: $(tail -3 "$d/verilate.log" | tr '\n' ' ')"
        failed=$((failed + 1))
        continue
    fi
    if ! make -s -C "$d" -f "V${top}_wrap.mk" >"$d/make.log" 2>&1; then
        echo "  FAILED $top -- make: $(tail -3 "$d/make.log" | tr '\n' ' ')"
        failed=$((failed + 1))
        continue
    fi
    if ! ${CXX:-c++} -O2 -std=c++17 -I. -I"$d" \
         -I"$VROOT/include" -I"$VROOT/include/vltstd" \
         -DPINS_HDR="\"V${top}_wrap.h\"" -DPINS_CLS="V${top}_wrap" \
         -DPINS_NAME="\"$top\"" -DPINS_BITS="$bits" \
         test_pads.cpp "$d"/*__ALL.a \
         "$d/verilated.o" "$d/verilated_threads.o" \
         -o "$d/test" >"$d/cc.log" 2>&1; then
        echo "  FAILED $top -- cc: $(tail -3 "$d/cc.log" | tr '\n' ' ')"
        failed=$((failed + 1))
        continue
    fi
    built=$((built + 1))
    "$d/test" || failed=$((failed + 1))
done

echo "pad layers: $built of $total drivable from C, $failed failed"
test "$failed" -eq 0
