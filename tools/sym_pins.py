"""Read a chip symbol's pin table off a CAD-generated schematic page.

A symbol is drawn as two columns of pins: a pin NUMBER just outside the
box and a pin NAME just inside it, on the same row. Pin names on the
left of the box are left-aligned at a fixed x; names on the right are
RIGHT-aligned, so they are matched on their end x instead -- which is
what a fixed-x match gets wrong, and it drops exactly the long names
(_RAS0, _DSACK0) a pinout cannot do without.

    sym_pins.py words.json y0 y1 L:num_x,name_x R:num_x,name_end_x ...
"""
import sys, json

words = json.load(open(sys.argv[1]))
y0, y1 = float(sys.argv[2]), float(sys.argv[3])
cols = []
for spec in sys.argv[4:]:
    side, xs = spec.split(':')
    a, b = [float(v) for v in xs.split(',')]
    cols.append((side.upper(), a, b))
TOL = 3.0

rows = {}
for x, ya, xe, yb, t in words:
    if y0 <= ya <= y1:
        rows.setdefault(round(ya, 0), []).append((x, xe, t))

pins = {}
for side, nx, mx in cols:
    for key, items in rows.items():
        num = [t for x, xe, t in items if abs(x - nx) < TOL and t.isdigit()]
        def names(k):
            got = []
            for x, xe, t in rows.get(k, []):
                hit = abs(xe - mx) < TOL if side == 'R' else abs(x - mx) < TOL
                if hit and not t.isdigit():
                    got.append(t)
            return got
        nam = names(key) or names(key - 1) or names(key + 1)
        if num and nam:
            p = int(num[0])
            if p in pins and pins[p] != nam[0]:
                print("CONFLICT at pin %d: %s vs %s" % (p, pins[p], nam[0]))
            pins[p] = nam[0]

print("pins found:", len(pins))
if pins:
    missing = [p for p in range(1, max(pins) + 1) if p not in pins]
    print("highest:", max(pins), "missing:", missing)
for p in sorted(pins):
    print("%4d  %s" % (p, pins[p]))
