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

`sym_pins.py` pairs pin numbers with pin names by row. A CAD symbol
draws the number just outside the box and the name just inside it, so
the two are at fixed x positions and share a y. Names on the LEFT of a
symbol are left-aligned and are matched on their start x; names on the
RIGHT are right-aligned and are matched on their **end** x — which is
why the `R:` form takes the right edge. Matching the right column on
its start x drops exactly the long names (`_RAS0`, `_DSACK0'`) that a
pinout cannot do without, which is how this was found.

It prints how many pins it found, the highest, and which are missing, so
an incomplete read is obvious rather than silent.

## What has been read this way

* **Ramsey**, from the Amiga 3000 Rev 9 schematic sheet 18 (U890):
  83 of 84 pins; pin 12 is not drawn on the symbol, whose left column
  runs 11, 63, 13. See `rtl/ramsey/ramsey_pins.sv`.

## What has not, and why

The other A3000 chips are harder for two reasons, and both are work
rather than obstacles:

* **four-sided symbols.** Fat Gary is drawn as a square with rotated
  text on the top and bottom edges, so the row-pairing above does not
  apply to those two sides.
* **pins spread across sheets.** Super Buster's symbol on sheet 14
  carries 43 of its pins; the rest are on the sheets where those
  signals live. A complete pinout means reconciling several sheets and
  checking that no pin appears twice with different names.

Anyone picking that up should keep the rule that produced the Ramsey
table: extract, report what is missing, and reproduce a damaged
document rather than repairing it by inference.
