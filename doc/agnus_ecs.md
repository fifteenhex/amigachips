# 8372A / 8375 Fat(ter) Agnus — the ECS Agnus

Status: **done** — core, pads and the pin numbering (the PLCC-84's) — 63 checks, 52 mutations, 11183 cells / 1600 flops
(an 8370 is 10236 / 1440, so ECS costs 947 cells and 160 flops). Verified in simulation only.
`rtl/agnus8367/agnus_ecs.sv`, which is the tie-off; the behaviour lives
in `agnus_beam.sv` and `agnus_bpldma.sv` behind an `ECS` parameter, and
the rest of the chip is [Fat Agnus](agnus8367.md#fat-agnus--8370--8371).

Pads: `rtl/agnus8367/agnus_ecs_pins.sv` — the electrical layer **and the
pin numbering** for the 84-pin PLCC, which an 8372A shares with Fat
Agnus; the A600/A1200's 120-pin PQFP numbering is not in any document
here. See [pads.md](pads.md).

The same die, as far as this recreation is concerned, in two packages:
the **8372A** is the DIP-84 an A500 or A2000 can take, and the **8375**
is the PLCC-120 of the A600, A1200 and A3000. The difference is how much
chip RAM they address — 1 MB and 2 MB — and that is a parameter.

| Addition | Where |
|---|---|
| **the chip identification** | VPOSR bits 14..8, `agnus_fat.sv` |
| **a programmable beam** | BEAMCON0 + eleven registers, `agnus_beam.sv` |
| **an 11-bit vertical counter** | `agnus_beam.sv` |
| **DIWHIGH** | `agnus_bpldma.sv` |
| **1 MB or 2 MB of chip RAM** | the address mask in `agnus_fat.sv` |

## The identification

Software asks the chip what it is by reading VPOSR and looking at bits
14..8: zero is an OCS Agnus, non-zero is this. Kickstart uses it to
decide whether the ECS display modes exist and how much chip RAM to put
on the free list, so getting it wrong does not produce a subtle
difference — it produces a machine with the wrong amount of memory.

| Bit of the word | Meaning |
|---|---|
| 15 | LOF — **not** part of the identification |
| 13 | ECS Agnus |
| 12 | **NTSC mode** |
| 9 | AGA (Alice) |
| 7 | LOL — not part of it either |

**Bit 12 is live.** It is not the PAL/NTSC pin: it follows BEAMCON0's
PAL bit, which software can change. An A500+ switched to 60 Hz from
software reports NTSC afterwards, and a core that reports the pin tells
a lie that a program checking "am I in PAL?" believes.

The pin still decides at **reset**, which is how a machine comes up in
its own standard before any software runs: BEAMCON0's reset value has
the PAL bit set from it.

**UNVERIFIED: the values.** $20 for the ECS Agnus and bit 12 for NTSC
are what minimig uses and what WinUAE ORs in; nothing found so far
distinguishes an 8372A from an 8375 in that field, which fits — software
asks the memory how big it is, not the chip. `CHIP_ID` is a parameter
for that reason.

## The programmable beam

This is the real content of the chip. BEAMCON0 at `$1DC` plus eleven
registers replace the fixed PAL and NTSC timings with whatever software
asks for, which is what the productivity and super-hires modes are
built on and how an A3000 drives a VGA monitor at all.

| Register | Address | What |
|---|---|---|
| HTOTAL | `$1C0` | the **last** colour clock of a line |
| HSSTOP | `$1C2` | horizontal sync end |
| HBSTRT | `$1C4` | horizontal blank start |
| HBSTOP | `$1C6` | horizontal blank end |
| VTOTAL | `$1C8` | the **last** line of a frame |
| VSSTOP | `$1CA` | vertical sync end |
| VBSTRT | `$1CC` | vertical blank start |
| VBSTOP | `$1CE` | vertical blank end |
| BEAMCON0 | `$1DC` | the enables |
| HSSTRT | `$1DE` | horizontal sync start |
| VSSTRT | `$1E0` | vertical sync start |
| HCENTER | `$1E2` | sync position in the long field — **implemented**, see below |

BEAMCON0's bits, with the ones this implementation acts on in bold:

| Bit | Name | Meaning |
|---|---|---|
| **14** | **HARDDIS** | ignore the hard stops |
| **13** | **LPENDIS** | light pen disable |
| **12** | **VARVBEN** | use VBSTRT/VBSTOP |
| **11** | **LOLDIS** | no long lines |
| 10 | CSCBEN | composite sync on /CSY |
| **9** | **VARVSYEN** | use VSSTRT/VSSTOP |
| **8** | **VARHSYEN** | use HSSTRT/HSSTOP |
| **7** | **VARBEAMEN** | use HTOTAL/VTOTAL — the master switch |
| 6 | DISPLAYDUAL | |
| **5** | **PAL** | PAL rather than NTSC |
| 4 | VARCSYEN | |
| 3 | BLANKEN | |
| **2..0** | **CSYNCTRUE, VSYNCTRUE, HSYNCTRUE** | sync polarities, applied in the pad layer |

**VARBEAMEN is a master switch and the separate enables are not
redundant.** Software writes eleven registers one at a time; if each
took effect as it was written the display would be garbage in between.
And "a programmable line length with the standard sync position" is a
real configuration, which is why VARHSYEN exists at all. Every selector
here therefore needs VARBEAMEN *and* its own enable.

**HTOTAL and VTOTAL name the last count, not the length.** The line is
`HTOTAL + 1` colour clocks. Off by one here gives a picture that drifts
sideways by one pixel per line — a diagonal shear, which looks like a
monitor fault rather than a register fault.

**They are in colour clocks here.** minimig shifts these registers left
by one because its horizontal counter runs at twice the colour clock;
this one counts colour clocks, and copying the shift would put every
programmable mode out by a factor of two. The mutation suite has that
exact mutation in it.

**Blanking is a flip-flop, not a comparison.** The horizontal blank
*wraps around the end of a line* — it starts late and finishes early in
the next one — which a `h >= hbstrt && h < hbstop` comparison cannot
express. Worse, the default VBSTRT is line 0, where `v >= vbstrt` is
true for the whole frame and blanks the entire display. So blanking is
set at the start position and cleared at the stop position, which is
what the chip does and what makes the defaults mean what they say.

### Long lines

An NTSC line is 227.5 colour clocks on average because the lines
**alternate** between 227 and 228. **LOL** (VPOSR bit 7) says which kind
of line the beam is on, and **LOLDIS** switches the alternation off —
which a programmable mode needs, because a line that is sometimes one
colour clock longer puts a VGA monitor's sync out.

PAL has no long lines at all: 227 is not an average of anything. A core
that toggles LOL in PAL tells software a lie about a PAL machine, so
that is a mutation too.

LOL is read at the *start* of the line it describes. `line_start` is
high on the **last** colour clock of a line — it is what makes the
counter wrap — so at the moment the line count rolls over, LOL still
describes the line that is ending. The testbench reads it one colour
clock later for that reason, and the first version of the check did not
and compared against whichever answer happened to fit.

### The vertical counter is eleven bits

Because VTOTAL is: a programmable mode may have more than 512 lines.
VPOSR reports V10..V8 in bits 2..0 and VPOS writes all three, where OCS
has one bit in each. The copper's comparison stays nine bits on every
Agnus, ECS included — a wait cannot name a line above 511 whatever
VTOTAL says.

On an OCS part the top two bits read zero and nothing else changes,
which is checked by the OCS suites still passing unaltered.

## DIWHIGH

`$1E4`. On OCS the display window's high bits are not stored anywhere —
the hardware makes them up, which is the +256 rule. ECS keeps them in a
register:

| Bits | What |
|---|---|
| 2..0 | V10..V8 of DIWSTRT |
| 5 | H8 of DIWSTRT |
| 10..8 | V10..V8 of DIWSTOP |
| 13 | H8 of DIWSTOP |

**And the rule that makes it safe: writing DIWSTRT or DIWSTOP puts the
made-up values back.** That is why DIWHIGH is optional — software
written for an OCS machine sets the display window the old way and gets
the old behaviour on an ECS chip, because its own DIWSTRT write undoes
whatever was left in DIWHIGH. A core that kept the high bits across a
DIWSTRT write would show a correct display until some other program had
touched DIWHIGH, which is the worst kind of bug to find.

Note that each write only restores **its own** half: writing DIWSTRT
resets the start's high bits and leaves the stop's alone.

The layout above is not guessable and is taken from minimig.

## HCENTER, and vertical sync as a POSITION

An interlaced display's two fields are **half a line apart**, and that
half line lives in the vertical sync pulse: one field's starts where
horizontal sync starts, the other's starts halfway along the line — at
**HCENTER**. A receiver measures the displacement and puts the field
between the other's scanlines. Without it both fields land on top of
each other and an interlaced picture is a flickering non-interlaced one.

So vertical sync is **not a line comparison**: it is a flip-flop set and
cleared at (line, position) pairs. The four positions are minimig's
`agnus_beamcounter.v`, the only place found that writes them down:

| field | set | clear |
|---|---|---|
| short | VSSTRT, HSSTRT | VSSTOP, HCENTER |
| long | VSSTRT, HCENTER | VSSTOP + 1, HSSTRT |

Note the asymmetry: the long field's pulse starts half a line late and
so must end half a line late, which is the *next* line's HSSTRT — hence
VSSTOP + 1. A core that used VSSTOP there makes the long field's pulse
half a line short.

`tb_agnus_ecs.cpp` measures it the only way it can be measured: a
40-colour-clock line, interlaced, recording **where in the line** the
pulse rises in each kind of field — HSSTRT in the short one, HCENTER in
the long one, and moving HCENTER moves one and not the other.

## Composite sync, and the serration

/CSY carries both syncs on one wire, which is what a composite or
S-video encoder is given. Two things have to be true:

* it carries **both** pulses;
* it is **serrated** — released for one sync-pulse width immediately
  before each horizontal sync position — so that a receiver has
  something to lock its line oscillator to through a vertical pulse that
  would otherwise swallow three lines of them.

minimig records why the second one matters in practice: "apparently
generating csync from vsync alligned with leading edge of hsync results
in malfunction of the AD724 CVBS/S-Video encoder (no colour in
interlaced mode)".

## The sync polarities, BEAMCON0 2..0

CSYNCTRUE, VSYNCTRUE and HSYNCTRUE make the respective pulse active
**high** on the pin, which is what a monitor wanting positive sync needs
and is part of how an A3000 drives one. They come out of the core as a
three-bit bus and **the pad layer applies them**, because what they
change is the pin and not when the pulse happens — see
`rtl/agnus8367/agnus8367_pins.sv`. On an OCS part there is no BEAMCON0,
so all three read zero and every sync pin is active low, which is what
the asterisk in the pin table means.

## HARDDIS, and the hardware limits of the fetch

The bitplane fetch window has hardware stops as well as the software
ones: **colour clocks $18 to $D8**, whatever DDFSTRT and DDFSTOP say.
They are why a program that sets DDFSTRT to zero gets a display that
starts at $18 anyway, and they protect the slots to the left of $18,
which belong to refresh, the disk, the audio and the sprites.

**HARDDIS** (bit 14) removes them — and so does either programmable
enable, VARBEAMEN or VARVBEN, because software that has taken the beam
over has already said what its display window is and the limits exist to
protect a *fixed* one. That resolution is minimig's: `harddis_out =
harddis || varbeamen || varvben`. `agnus_beam.sv` does the OR and
`agnus_bpldma.sv` acts on it; the positions are minimig's too.

An OCS part has no BEAMCON0, so the limits always apply there — which
`tb_agnus8367.cpp` checks by writing $1DC with HARDDIS set and measuring
that nothing changed.

**On AGA, super-hires opens the stop as well**, measured on a real A4000
(22 Dec 2026; see [agnus_alice.md](agnus_alice.md), "The hard stop at
$D8"): lores and hires with DDFSTOP $E0 are clamped at $D8, super-hires
is not. WinUAE has that term (and UHRES); minimig does not. The same
measurement showed DDFSTRT and DDFSTOP driving a flip-flop that a line
end does not reset, so a DDFSTOP no line reaches starts the next line's
fetch at $18. Both are modelled for an eight-plane build only; this ECS
part was not measured and keeps minimig's rule. VARVBEN in the
horizontal term is minimig's and is unverified (WinUAE has it in the
vertical limit only).

## LPENDIS, and the light pen

A light pen is a photodiode in a stick, held against the screen: it
sees the beam go past and pulses **/LP** (pin 37 on an 8367, 78 on a Fat
Agnus), and Agnus latches **where the beam was** at that moment.
Software reads the latch through VPOSR and VHPOSR, the same two
registers as the live beam, with BPLCON0's **LPEN** bit deciding which
of the two they report. That is the whole point of a latch: by the time
an interrupt handler reads the live position the beam has moved on by
hundreds of pixels.

**LPENDIS** (bit 13) turns it off, which is what a machine with no pen
wants — the pin is an input with a pull-up on the board, and noise on it
would otherwise freeze what software reads from VPOSR.

The latch keeps the **first pulse of each frame** and is re-armed at the
start of the next one. A pen fires once a frame by nature, so a second
pulse in the same frame is a reflection or a glitch; and re-arming per
frame is what lets software read the position for the frame it has just
been interrupted about. **That rule is this core's reading**: that the
position is latched on the pin and read through VPOSR/VHPOSR is what the
registers are for, but exactly when the real chip clears the latch is in
no document found here.

LOF and LOL are **not** latched. They say what kind of frame and line
the machine is on, not where the beam was, and software reading them is
asking about the present.

## What is not implemented

Each carries a named lint waiver in `rtl/amigachips.vlt`.

**Four bits of BEAMCON0**, and each has its own reason rather than
being a batch. Note that three of the four are *blocked on documents
that do not exist* rather than work waiting to be done:

* **10 CSCBEN** and **3 BLANKEN** — both change *what /CSY carries*, and
  no document found says what. The names suggest composite blanking, and
  a guess would put the wrong signal on a pin that goes to an encoder.
* **6 DISPLAYDUAL** — the dual-playfield half of **UHRES**, and this
  one is **blocked rather than unbuilt**. UHRES is enabled by BPLCON0
  bit 7 and uses a register set of its own — BPLHSTRT, BPLHSTOP,
  BPLHMOD, BPLHDAT, SPRHSTRT, SPRHSTOP and extra DMACON bits — and what
  the chip *does* with them is in no document found here. The register
  addresses are known and nothing else is: minimig, which implements
  everything else in this chipset, decodes BPLCON0 bit 7 into a wire
  called `uhres`, comments that it "needs bits in DMACON also", and
  stops there, and its BPLHDAT decode is wired to zero. Commodore never
  finished the feature and no software uses it. Guessing it would mean
  inventing a display mode.
* **4 VARCSYEN** — "use the variable composite sync", and there is
  nothing left for it to select: the composite sync here is built from
  the two syncs, each of which already follows its own enable, so the
  programmable positions are in it already.

**The ECS display modes themselves** — productivity and super-hires are
Denise's side of the work (bandwidth and pixel clock), and belong to
Super Denise. Agnus's part of them is the programmable beam, which is
here.

## Open questions

1. **The identification values**, as above.
2. **Whether an 8375 differs from an 8372A in any software-visible way**
   beyond the address range. Nothing found so far says it does.
3. **The sync and blank defaults.** They are the OCS ones, which are
   themselves parameters with approximate values — see
   [agnus8367.md](agnus8367.md). A programmable mode overrides all of
   them, so this matters least where it is most used.
