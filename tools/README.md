# tools

Two scripts for reading a pinout off a document instead of transcribing
it by eye. They exist because a pin table typed out by hand cannot be
checked, and a wrong pin number is the one mistake in this project that
destroys hardware.

```
python3 tools/pdf_words.py <schematic.pdf> <page> words.json
python3 tools/sym_pins.py words.json <y0> <y1> L:<num_x>,<name_x> R:<num_x>,<name_end_x>
```

`pdf_words.py` dumps every word on a page with its bounding box (it
needs PyMuPDF; run it from outside the directory the PDF is in, and
with `python3` rather than `python3 -I`, so the module is found).

`sym_pins.py` pairs pin numbers with pin names. A CAD symbol draws the
number just outside the box and the name just inside it, so the two are
at fixed x positions and share a row — and every one of the six rules
below was added because a table came out wrong without it:

* **names on the LEFT are left-aligned; names on the RIGHT are
  right-aligned.** The `R:` form therefore takes the name column's
  right edge. Matching the right column on its start x drops exactly
  the long names (`_RAS0`, `_DSACK0'`) a pinout cannot do without.
* **the search runs from the NAME, not from the number.** Pin numbers
  are set outside the box and a one-digit number does not start where a
  two-digit one does, so "the name beside this number" misses every
  single-digit pin — nine of Fat Agnus's, when this was found.
* **the row is matched by centre, weighted ten times the horizontal
  gap.** Rows are about four units apart and the boxes six tall, so a
  plain overlap test pairs every name with its *neighbour's* number and
  reports a conflict on every pin.
* **the number's own column is weighted hardest of the three.** A
  neighbouring component's pin number can sit on exactly the right row,
  immediately outside the box, and only "it is not in the pin-number
  column" tells it apart. That one cost Amber's pin 65.

It prints how many pins it found, the highest, and which are missing,
and shouts CONFLICT when two names claim one pin — so an incomplete or
confused read is obvious rather than silent. `T:` and `B:` handle the
top and bottom edges of a four-sided symbol, where the names are
rotated (a word taller than it is wide) and the pairing is by x.

For the top and bottom edges of a four-sided symbol there are two more:

* **a rotated name is matched on the edge FACING the numbers** — a top
  edge has the names starting at a common y, a bottom edge has them
  *ending* at one, because they are aligned against the box and vary in
  length.
* **the number is offset from its name by a constant, and the sign of
  it differs between sheets**: on the A3000's Super Buster the number
  sits about four units right of the rotated name, on its Fat Agnus
  about three units left. So the offset is **fitted** — every observed
  difference is a candidate and the one that places the most pins wins.
  Voting on the offsets by frequency is not enough, and that was the
  bug: on a row of evenly spaced pins, "every number against the name
  one place along" is as common as the true offset and can beat it,
  which reads as a plausible pinout shifted by one pin.

Tuning, all through the environment: `SYM_TOL` (column tolerance, 3),
`SYM_YTOL` (rotated-pin window, 5), `SYM_ROWTOL` (row centres, 4),
`SYM_XGAP` (how far outside the box a number may sit, 12).

## What has been read this way

All from the Amiga 3000 Rev 9 schematic, and all complete — every pin
of the package present exactly once, which is the extraction's own
check:

| Chip | Sheet | Pins | In |
|---|---|---|---|
| Ramsey | 18, U890 | 84 of 84 | `rtl/ramsey/ramsey_pins.sv` |
| Fat Agnus 8372 | 5, U205 | 84 of 84 | `rtl/agnus8367/agnus_fat_pins.sv` |
| Amber | 11 | 68 of 68 | `rtl/amber/amber_pins.sv` |
| Super DMAC | 15 | 84 of 84 | `rtl/dmac/dmac_pins.sv` |
| Super Buster | 14, U700 | 84 of 84 | `rtl/superbuster/superbuster_pins.sv` |

Fat Agnus's is the interesting one: it is a **second** source for a
table the Hardware Reference Manual's Appendix J also gives, and the two
disagree in three places. The wrapper records all three rather than
choosing, and the schematic repairs the appendix's damage at pin 18 and
its six missing pins.

## What has not, and why

* **Fat Gary** (sheet 3, U110) has **two number columns on its left
  side and uses them inconsistently**. The row carrying `A31` has `31`
  at x 514.3 and `2` at 528.6; the row carrying `DSACK0` has `29` at
  514.2 and nothing in the inner column; `SIZE1`'s row has `28` at
  524.1, which is the inner column right-aligned for two digits. So on
  the address rows the outer number looks like the *bus bit index* and
  the inner one like the pin, and on the control rows that pattern
  breaks. Pairing either column alone produces a complete-looking table
  with four conflicts — which is the useful part: the tool says so
  rather than picking one. **Not extracted, deliberately**; a look at
  the drawing itself (rather than its text) would settle it in a
  minute.
* **Alice and Lisa** need the A4000 schematic, which is published as
  scanned images rather than vector PDFs, so there is no text to read.
  (The A3000 has an 8372A rather than an Alice, so its schematic cannot
  help.)
* **Buster, Gayle, Budgie, Akiko and the keyboard MCU** are not in any
  document on this machine: they want the A2000, A1200, CD32 and
  keyboard schematics respectively.

Anyone picking that up should keep the rule that produced the tables
above: extract, report what is missing, and reproduce a damaged
document rather than repairing it by inference.
