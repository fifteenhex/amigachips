#!/usr/bin/env python3
"""survey.py - which modules of this repo an emulator can reach.

COUNTED, NOT CLAIMED, and the distinction cost a round of review: an
earlier version of this survey called a module "inside a bridge model"
if it was neither a model nor a pad layer, which is not evidence of
anything -- it was the definition of the leftovers. cia8520_bus was in
that column for weeks while being compiled into nothing at all, because
the only module that instantiates it is a pad layer and no pad layer
was built.

So every claim here is read from the build:

  * a BRIDGE MODEL is a TOP_<name> in the Makefile -- verilated as its
    own top level, with a C interface over it.
  * a module is INSIDE one if its FILE is in that model's SRC_<name>
    list, which is what the compiler was actually given. The model
    names are printed, so the claim can be checked by hand.
  * anything in neither column is UNREACHED and is printed as such.

The variables are asked of make rather than parsed out of the
Makefile, so $(RTL), $(SRC_cia) and the generated pad wrapper all come
out as the paths the build uses.

SPDX-License-Identifier: GPL-2.0-only
Copyright (C) 2026 amigachips contributors
"""
import os
import re
import subprocess
import sys

RTL = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "rtl")


def mkvar(name):
    out = subprocess.run(["make", "-s", "print-" + name],
                         cwd=os.path.dirname(os.path.abspath(__file__)),
                         capture_output=True, text=True, check=True)
    return out.stdout.split()


def main():
    # every module in the repo, and the file it is in
    mods = {}
    for d in sorted(os.listdir(RTL)):
        p = os.path.join(RTL, d)
        if not os.path.isdir(p):
            continue
        for f in sorted(os.listdir(p)):
            if not f.endswith(".sv"):
                continue
            src = open(os.path.join(p, f)).read()
            for m in re.finditer(r"^module\s+(\w+)", src, re.M):
                mods[m.group(1)] = os.path.realpath(os.path.join(p, f))

    models = mkvar("MODELS_L")
    tops, srcs = {}, {}
    for m in models:
        tops[m] = mkvar("TOP_" + m)[0]
        srcs[m] = [os.path.realpath(s) for s in mkvar("SRC_" + m)]

    built = {}                  # module -> the model it is the top of
    for m in models:
        built.setdefault(tops[m], []).append(m)

    inside = {}                 # module -> models whose sources include it
    for name, path in mods.items():
        if name in built:
            continue
        who = [m for m in models if path in srcs[m]]
        if who:
            inside[name] = who

    # A PAD LAYER IS NEVER A TOP LEVEL HERE: a host cannot drive a
    # verilated inout, so what gets built is a generated wrapper
    # around it and the pad layer is one level in. Every one of them
    # is verilated and driven from C by padcheck.sh, which is a
    # weaker claim than being in the library and a stronger one than
    # nothing -- so it is its own column rather than either.
    pads = sorted(m for m in mods if m.endswith("_pins"))
    in_lib = [p for p in pads if p in built or p in inside]
    rest = sorted(m for m in mods
                  if m not in built and m not in inside
                  and m not in pads)

    print("modules %d" % len(mods))
    print("  %d are a bridge model's top level" % len(built))
    print("  %d are compiled into one (the file is in its SRC list)"
          % len(inside))
    print("  %d are pad layers: all driven from C by `make pads`,"
          % len(pads))
    print("       %d of them in the library (%s)"
          % (len(in_lib), " ".join(in_lib) if in_lib else "none"))
    print("  %d are reached by nothing" % len(rest))
    print()
    for name in sorted(inside):
        print("  inside    %-24s %s" % (name, " ".join(sorted(inside[name]))))
    print()
    for name in pads:
        print("  pads      %-24s %s"
              % (name, "in the library" if name in in_lib
                 else "`make pads` only"))
    print()
    for name in rest:
        print("  UNREACHED %s" % name)
    return 0


sys.exit(main())
