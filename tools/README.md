# tools

Two scripts for reading a pinout off a document instead of transcribing
it by eye. They exist because a pin table typed out by hand cannot be
checked, and a wrong pin number is the one mistake in this project that
destroys hardware.

```
python3 tools/sym_find.py <schematic.pdf> '<regex>'
python3 tools/pdf_words.py <schematic.pdf> <page> words.json
python3 tools/sym_pins.py words.json <y0> <y1> L:<num_x>,<name_x> R:<num_x>,<name_end_x>
python3 tools/sym_merge.py <total_pins> < specs      # one line per fragment
python3 tools/pdf_crop.py <schematic.pdf> <page> x0,y0,x1,y1 out.png [zoom]
```

`sym_find.py` answers "where is this part drawn?", which is the first
question and was for a long time answered by reading sheet titles.
Give it a designator or a part name and it prints every page that word
appears on **with the count of pin numbers around it** — because the
designator also appears in the key-components table and in notes, and
only the crowd of numbers tells a symbol from a mention. Akiko's five
fragments and Budgie's four were found with one command each, after
months of "the rest of the symbol has not been located".

`sym_merge.py` is for a part drawn across several sheets: give it a
line per fragment and it runs the extractor over each, reports any pin
two fragments disagree about, and says which of the package's pins are
still missing. A fragment line may start with `NAME=VALUE` tokens,
which apply to that fragment only — fragments of one chip do not share
a tolerance.

`pdf_words.py` dumps every word on a page with its bounding box (it
needs PyMuPDF; run it from outside the directory the PDF is in, and
with `python3` rather than `python3 -I`, so the module is found).
`pdf_crop.py` renders a region of a page as a PNG, which is how a
symbol gets looked at when the text alone is ambiguous.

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

And one that is not about geometry at all:

* **a y window is not a fence.** Akiko's supply pins are on the CD32's
  decoupling sheet, which puts several parts' power groups on one row,
  so a pairing with no x limit matched *another chip's* `Vcc6` to this
  one's pin number — and reported no conflict while doing it, because
  nothing was inconsistent, only wrong. `SYM_XRANGE` fences the symbol
  off, and it is needed on every fragment that shares a sheet with
  another part's pins.

Tuning, all through the environment: `SYM_TOL` (column tolerance, 3),
`SYM_YTOL` (rotated-pin window, 5), `SYM_ROWTOL` (row centres, 4),
`SYM_XGAP` (how far outside the box a number may sit, 12),
`SYM_XRANGE` (`x0,x1`, no default).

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
| Fat Gary | 3, U110 | 84 of 84 | `rtl/fatgary/fatgary_pins.sv` |

And from the **Amiga 4000 Rev B** schematic (`A4000_Rb.pdf`, the
AmigaWiki vector edition — the scanned A4000 schematics have no text
layer and are no use here):

| Chip | Sheet | Pins | In |
|---|---|---|---|
| Alice 8374 | 5, U211 | 84 of 84 | `rtl/agnus8367/agnus_alice_pins.sv` |
| Lisa | 10 | 84 of 84 | `rtl/denise8362/denise_lisa_pins.sv` |

And from the A2000 Rev 6, A1200 Rev 2 and CD32 Rev 4 schematics:

| Chip | Where | Pins | Note |
|---|---|---|---|
| Buster | A2000 sheet 9, U800 | 44 of 48 | the supply pins are not drawn |
| Gayle | A1200 sheets 3, 9, 12, U5 | 78 of 84 | merged with `sym_merge.py` |
| Budgie | A1200 sheets 4, 5, 7, 12, U20 | 128 of 128 | complete |
| Akiko | CD32 sheets 3, 4, 7, 11, U5 | 160 of 160 | complete |
| Bridgette | A4000 sheets 6, 13, U250 | 100 of 100 | complete |

The fragment specs for those last three are kept outside the repo, in
`~/amigachips-pins/*.specs`, because they are coordinates into
documents the repo does not ship. Each is a `sym_merge.py` input and
reproduces its table exactly.

Lisa's bottom edge has **two** number bands: the one against the box is
the pin number and the one below it is the bus bit index (RGA1 is pin
19, and the `1` under it is the 1 in RGA1). Same trap as Fat Gary's two
columns, and the same answer — the band nearest the symbol is the pin.

Fat Agnus's is the interesting one: it is a **second** source for a
table the Hardware Reference Manual's Appendix J also gives, and the two
disagree in three places. The wrapper records all three rather than
choosing, and the schematic repairs the appendix's damage at pin 18 and
its six missing pins.

## What has not, and why

* ~~**Fat Gary**~~ — **done, and worth reading as a method.** Its
  symbol has two number columns on the left and the extraction refused
  to guess: pairing either alone gave a complete-looking table with
  four conflicts, which is the tool doing its job. What settled it was
  **rendering the drawing** (`tools/pdf_crop.py`) and looking: the
  inner number is the pin and the outer one is the *bus bit index*,
  drawn against the address bus line, which is why A31's outer number
  is 31 and A15's is 15. The extracted table was then checked against
  the rendered symbol pin by pin.

  The lesson is the order: extract first, let the tool report its
  conflicts, and go to the picture for the thing the text cannot
  express — not the other way round, which is transcription with extra
  steps.
* ~~**Alice and Lisa**~~ — done, from the A4000 Rev B vector schematic
  rather than the scanned edition.
* ~~**Buster and Gayle**~~ — done, from the A2000 Rev 6 and A1200 Rev 2
  schematics. Buster's symbol does not draw its supply pins (44 of 48);
  Gayle's is split across three sheets and `sym_merge.py` puts them
  together (78 of 84, no conflicts).
* ~~**Budgie, Akiko and Bridgette**~~ — **done, and the thing that was
  missing was not a technique but a search.** All three were partial
  for one reason: "the rest of the symbol has not been located." The
  symbols were never hidden; nobody had asked the document where they
  were. `sym_find.py` is four lines of real work and it found Akiko's
  five fragments, Budgie's four and Bridgette's two in three commands.

  The three of them also moved the project's understanding more than
  any other extraction, which is the argument for doing this before
  writing a core rather than after:

  * **Akiko is most of a CD32.** Besides the chunky-to-planar
    converter and the NVRAM, the symbol carries a 32-bit chip RAM
    controller (`DRD(0:31)`, four `CAS_`s, `RAS_`, `BWE_`, `DRA(0:1)`),
    the chip and register selects (`_RAMEN`, `_REGEN`, `_BLS`, `_DBR`),
    the joystick and keyboard lines — and **the CD interface**:
    `IF_CLK`/`IF_DATA`/`IF_DIR` to the drive, `SUB_CLK`/`SUB_DATA`/
    `SUB_SCOR`/`SUB_WFCLK` for subcode, and
    `DA_BCLK`/`DA_LRCLK`/`DA_DATA`/`DA_C2PO` out to the audio DAC. The
    protocol is still unpublished, but "no specification" and "no
    information" are not the same thing: the sheet is titled
    SUBCODE/COMMAND I/F, so the command path is three wires and
    serial, and the CD audio never touches the CPU.
  * **Budgie is Gary and Bridgette as well as a decoder.** It has
    `XD(0:15)` facing the chipset against `D(0:31)` facing the CPU, so
    the A1200's 32-to-16 narrowing is Budgie's; and `OSC`, `C28MHz`,
    `CPUCLK`, `CDAC_`, `C7MHz`, `CCK`, `CCK_4`, `XCLK`, `XCLKEN_` —
    the whole clock tree that is Fat Gary's on an A3000.
  * **Bridgette has three buses, not two.** `PD(0:31)` to the
    processor, `CD(0:31)` to the chip bus and `XD(0:15)` to the
    expansion bus: the 16-bit side is **Zorro**, not the chipset,
    which on an A4000 is 32 bits wide like everything else. Its
    control pins are two latching transceivers' worth —
    `CDIR`/`_CLATCH`/`_COEL`/`_COEH`/`_CBR`/`CBR_DIR` and
    `XDIR`/`_XOEL`/`_XOEH`/`XSTORED`/`XCLK` — and there is no `/UDS`
    or `/LDS` anywhere on the package.
* **The keyboard MCU** is a package inside the keyboard; no computer
  schematic shows more than the connector. It is the only chip here
  whose table came from a datasheet rather than a board.

Anyone picking that up should keep the rule that produced the tables
above: extract, report what is missing, and reproduce a damaged
document rather than repairing it by inference. And ask the document
where the part is before concluding it is not there.
