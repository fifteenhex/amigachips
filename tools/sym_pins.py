"""Read a chip symbol's pin table off a CAD-generated schematic page.

A symbol is drawn as two columns of pins: a pin NUMBER just outside the
box and a pin NAME just inside it, on the same row. This pairs them up
by looking, for each number, for the nearest name in its column.

Two things that cost a debugging round each:

  * names on the LEFT of a symbol are left-aligned and are matched on
    their start x; names on the RIGHT are RIGHT-aligned and have to be
    matched on their END x. Matching the right column on its start x
    drops exactly the long names (_RAS0, _DSACK0') a pinout cannot do
    without.
  * the number and the name are not at the same y to the pixel -- they
    can differ by a few units -- so the pairing is a nearest-match
    within a window and not an exact row.

    sym_pins.py words.json y0 y1 L:<num_x>,<name_x> R:<num_x>,<name_end_x>
                           T:<num_y>,<name_y> ...

A four-sided symbol -- a PQFP or PLCC drawn as a square -- has pins on
its top and bottom edges too, with the names ROTATED (a word whose box
is taller than it is wide). Those are paired by x rather than by y:
`T:` and `B:` take the number row's y and the rotated names' y.

SYM_TOL sets the column tolerance (default 3) and SYM_YTOL the vertical
window (default 5).
"""
import os, sys, json

words = json.load(open(sys.argv[1]))
y0, y1 = float(sys.argv[2]), float(sys.argv[3])
cols = []
for spec in sys.argv[4:]:
    side, xs = spec.split(':')
    a, b = [float(v) for v in xs.split(',')]
    cols.append((side.upper(), a, b))

TOL = float(os.environ.get('SYM_TOL', '3.0'))
YTOL = float(os.environ.get('SYM_YTOL', '5.0'))
ROWTOL = float(os.environ.get('SYM_ROWTOL', '4.0'))
# How far outside the box a pin number may sit. Immediately outside, on
# every symbol seen so far; a generous window lets a neighbouring
# component's pin number win on cost.
XGAP = float(os.environ.get('SYM_XGAP', '12.0'))

# A y window is enough for a symbol drawn alone on its sheet, and not
# enough for Akiko's supply fragment: the CD32's decoupling sheet puts
# several parts' power groups on ONE row, so a pairing with no x window
# matches another chip's `Vcc6` to this one's pin number and reports no
# conflict while doing it. SYM_XRANGE="x0,x1" fences the symbol off.
XRANGE = os.environ.get('SYM_XRANGE')
if XRANGE:
    xa, xb = [float(v) for v in XRANGE.split(',')]
else:
    xa, xb = float('-inf'), float('inf')

inrange = [w for w in words
           if y0 <= w[1] <= y1 and xa <= (w[0] + w[2]) / 2 <= xb]
pins = {}

def add(p, name):
    if p in pins and pins[p] != name:
        print("CONFLICT at pin %d: %s vs %s" % (p, pins[p], name))
    pins[p] = name

for side, nx, mx in cols:
    if side in ('T', 'B'):
        # Numbers in a row at y = nx, rotated names at y = mx. Paired by
        # x: a rotated name sits under (or over) its own number.
        nums = [w for w in inrange if abs(w[1] - nx) < TOL and w[4].isdigit()]
        # Rotated names are matched on the edge FACING the numbers: a
        # top edge has them starting at a common y and a bottom edge has
        # them ENDING at one, because they are bottom-aligned against
        # the box and vary in length. Matching the wrong edge finds only
        # the names that happen to be the same length.
        names = [w for w in inrange
                 if abs((w[1] if side == 'T' else w[3]) - mx) < TOL
                 and not w[4].isdigit()
                 and (w[3] - w[1]) > (w[2] - w[0])]       # rotated
        # THE NUMBER IS OFFSET FROM ITS NAME BY A CONSTANT, and the
        # sign of it differs between sheets: on the A3000's Super Buster
        # the number sits about four units right of the rotated name, on
        # its Fat Agnus about three units LEFT. So the offset is FITTED:
        # every observed (number.x - name.x) is a candidate, and the one
        # that lines up the most pins wins, ties going to the smallest.
        #
        # Voting on the offsets by frequency is not enough and that was
        # the bug: on a row of evenly spaced pins, "every number against
        # the name one place along" is as common as the true offset and
        # can beat it. Counting how many pins an offset actually places
        # cannot be fooled that way.
        # Fit, match, and fit again for whatever is left: a staggered
        # label can use a second offset -- Fat Gary's TEST pin sits
        # 6.7 units from its number where the supply pins beside it sit
        # 3.3 -- and one fit leaves those unplaced rather than
        # mispairing them, which is the right failure but not the right
        # answer.
        left = list(nums)
        for _ in range(3):
            if not left:
                break
            cands = sorted({x - nx2
                            for x, ya, xe, yb, t in left
                            for nx2, nya, nxe, nyb, nt in names
                            if abs(x - nx2) < 12},
                           key=abs)
            best_off, best_score = None, 0
            for d in cands:
                score = sum(1 for x, ya, xe, yb, t in left
                            if any(abs(x - (nx2 + d)) < 1.0
                                   for nx2, nya, nxe, nyb, nt in names))
                if score > best_score:
                    best_off, best_score = d, score
            if best_off is None:
                break
            still = []
            for num in left:
                x, ya, xe, yb, t = num
                best, bestd = None, 1.5
                for nx2, nya, nxe, nyb, nt in names:
                    d = abs(x - (nx2 + best_off))
                    if d < bestd:
                        best, bestd = nt, d
                if best is None:
                    still.append(num)
                else:
                    add(int(t), best)
            if len(still) == len(left):
                break
            left = still
        continue
        for x, ya, xe, yb, t in nums:
            best, bestd = None, 1.5
            for nx2, nya, nxe, nyb, nt in names:
                d = abs(x - (nx2 + best_off))
                if d < bestd:
                    best, bestd = nt, d
            if best is not None:
                add(int(t), best)
        continue
        off = votes.most_common(1)[0][0]
        for x, ya, xe, yb, t in nums:
            best, bestd = None, 2.5
            for nx2, nya, nxe, nyb, nt in names:
                d = abs(x - (nx2 + off))
                if d < bestd:
                    best, bestd = nt, d
            if best is not None:
                add(int(t), best)
        continue

    # THE SEARCH RUNS FROM THE NAME, not from the number, because the
    # names are the reliably aligned column: pin numbers are set outside
    # the box and a one-digit number does not start where a two-digit
    # one does. Looking for "the number just outside this name, on this
    # row" finds both; looking for "the name beside this number" misses
    # every single-digit pin, which is how this was found.
    names = [w for w in inrange
             if not w[4].isdigit()
             and (abs(w[2] - mx) < TOL if side == 'R' else abs(w[0] - mx) < TOL)]
    nums = [w for w in inrange if w[4].isdigit()]
    for x, ya, xe, yb, t in names:
        best, bestcost = None, 1e9
        for nx2, nya, nxe, nyb, nt in nums:
            dy = abs((nya + nyb) / 2 - (ya + yb) / 2)
            dx = (x - nxe) if side == 'L' else (nx2 - xe)
            if dy > ROWTOL or not (0 <= dx < XGAP):
                continue
            # ROW FIRST, then column. Rows are about four units apart
            # and the boxes six tall, so a pure overlap test pairs every
            # name with its neighbour's number; a pure x test pairs it
            # with whichever is nearest horizontally, which on a
            # staggered column is the row above. Weighting dy ten times
            # dx picks the right row and then the nearest number in it.
            # ...and the number's own column, weighted hardest of the
            # three: a neighbouring component's pin number can sit on
            # exactly the right row immediately outside the box, and
            # only "it is not in the pin-number column" tells it apart.
            cost = dy * 10 + dx + abs(nx2 - nx) * 20
            if cost < bestcost:
                best, bestcost = nt, cost
        if best is not None:
            add(int(best), t)

print("pins found:", len(pins))
if pins:
    missing = [p for p in range(1, max(pins) + 1) if p not in pins]
    print("highest:", max(pins), "missing:", missing)
for p in sorted(pins):
    print("%4d  %s" % (p, pins[p]))
