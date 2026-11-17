"""Find which pages of a schematic draw a part, and where on them.

A part split across sheets is the normal case in these documents, and
the fragments are what a pin table is missing. This prints, for every
page, each match of a regex over the page's words together with its
box -- so `sym_probe.py` and then `sym_pins.py` can be pointed at it.

    python3 tools/sym_find.py <schematic.pdf> '<regex>'

It also prints, for each match, how many digit-only words sit within
60 units of it: a designator beside a real symbol has a crowd of pin
numbers around it, a designator in a bill of materials or a note does
not. That number is the whole reason this exists -- "U5 appears on
nine sheets" is not useful, "U5 has 40 numbers around it on sheet 7"
is.

Needs PyMuPDF: run with `python3` (not `python3 -I`) and from a
directory that is not the one holding the PDF.

SPDX-License-Identifier: GPL-2.0-only
Copyright (C) 2026 amigachips contributors
"""
import re
import sys

import fitz


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    doc = fitz.open(sys.argv[1])
    pat = re.compile(sys.argv[2], re.I)
    for pno in range(doc.page_count):
        words = doc[pno].get_text("words")
        hits = [w for w in words if pat.fullmatch(w[4])]
        if not hits:
            continue
        nums = [w for w in words if w[4].isdigit()]
        for h in hits:
            cx, cy = (h[0] + h[2]) / 2, (h[1] + h[3]) / 2
            near = sum(1 for n in nums
                       if abs((n[0] + n[2]) / 2 - cx) < 60
                       and abs((n[1] + n[3]) / 2 - cy) < 60)
            print(f"page {pno + 1:3d}  {h[4]:16s} "
                  f"x {h[0]:7.1f}..{h[2]:7.1f}  y {h[1]:7.1f}..{h[3]:7.1f}  "
                  f"numbers near: {near}")


if __name__ == "__main__":
    main()
