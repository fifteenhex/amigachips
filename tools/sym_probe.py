"""Guess a symbol's pin columns on a page, around a reference point.

Prints the candidate number columns and name columns near a label --
which is the tedious part of pointing sym_pins.py at a symbol. It is a
hint, not an answer: the specs still have to be checked against what
the extraction reports.
"""
import json, sys, collections

w = json.load(open(sys.argv[1]))
cx, cy, rx, ry = [float(v) for v in sys.argv[2:6]]
seg = [t for t in w if abs(t[0] - cx) < rx and abs(t[1] - cy) < ry]
nums = collections.Counter(round(t[0], 1) for t in seg if t[4].isdigit())
starts = collections.Counter(round(t[0], 1) for t in seg if not t[4].isdigit())
ends = collections.Counter(round(t[2], 1) for t in seg if not t[4].isdigit())
rot = [t for t in seg if (t[3] - t[1]) > (t[2] - t[0]) and not t[4].isdigit()]
rows = collections.Counter(round(t[1], 1) for t in seg if t[4].isdigit())
print("number columns :", nums.most_common(6))
print("name starts    :", starts.most_common(6))
print("name ends      :", ends.most_common(6))
print("number rows    :", rows.most_common(6))
print("rotated (y0,y1):",
      collections.Counter((round(t[1], 1), round(t[3], 1)) for t in rot).most_common(6))
