"""Merge the pin tables of one chip drawn across several sheets.

A big part is often split over two or three sheets, each carrying a
fragment of the symbol with its own columns. Give this a line per
fragment -- `page.json y0 y1 COLSPEC...` -- and it runs the extractor
over each and merges, reporting any pin that two fragments disagree
about and which pins of the package are still missing.

    sym_merge.py <total_pins> <<'SPECS'
    /tmp/p3.json 420 760 L:716.0,726.9 R:842.3,838.5
    SYM_XRANGE=190,290 /tmp/p7.json 100 500 L:300.0,310.0
    SPECS

A line may begin with `NAME=VALUE` tokens, which are set in the
environment of that fragment's extraction only. Fragments of one chip
do not share a tolerance: Akiko's supply sheet needs a wider row
window and an x fence that would be wrong on its bus sheets.
"""
import os, subprocess, sys

total = int(sys.argv[1])
here = os.path.dirname(os.path.abspath(__file__))
pins, where = {}, {}
for line in sys.stdin:
    spec = line.split()
    if not spec:
        continue
    env = dict(os.environ)
    while spec and '=' in spec[0] and spec[0].split('=')[0].isupper():
        k, v = spec[0].split('=', 1)
        env[k] = v
        spec = spec[1:]
    if not spec:
        continue
    out = subprocess.run([sys.executable, os.path.join(here, 'sym_pins.py')] + spec,
                         capture_output=True, text=True, env=env).stdout
    for l in out.split('\n'):
        f = l.split()
        if len(f) == 2 and f[0].isdigit():
            p, name = int(f[0]), f[1]
            if p in pins and pins[p] != name:
                print("CONFLICT pin %d: %s (%s) vs %s (%s)"
                      % (p, pins[p], where[p], name, spec[0]))
            pins[p] = name
            where[p] = spec[0]

missing = [p for p in range(1, total + 1) if p not in pins]
print("merged: %d of %d pins; missing %s" % (len(pins), total, missing))
for p in sorted(pins):
    print("%4d  %s" % (p, pins[p]))
