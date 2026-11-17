# 8361 / 8367 Agnus — the address generator

Status: **core and pads** — all six blocks done and wired
together as a chip. Verified in
simulation only. OCS Agnus (8361 NTSC / 8367 PAL); Fat Agnus, ECS Agnus
and AGA Alice are separate entries in the roadmap.

Pads: `rtl/agnus8367/agnus8367_pins.sv`, and
`agnus_fat_pins.sv` for the Fat Agnus below — the electrical layer; the
pin numbering is absent. See [pads.md](pads.md). The data pins are
driven three ways here (an RGA register write, a chip RAM write, a read
of one of Agnus's own three registers) and the wrapper's header says in
which order and why.

Agnus owns the chip RAM bus and the machine's sense of time. It counts
the beam, hands out one memory cycle at a time, holds every DMA pointer
in the machine, runs the copper and the blitter, and feeds Denise its
bitplane data. The CPU gets what is left over — which is why an Amiga
slows down when the display gets wide.

| Block | What it is | Status |
|---|---|---|
| **Beam counters** | the two counters, sync, VPOSR/VHPOSR, interlace | **done** — 206 cells / 19 flops |
| **DMA allocator** | DMACON and the time-slot arbitration | **done** — the manual's counts and priority order |
| **Bitplane DMA** | pointers, modulos, the display and fetch windows | **done** |
| **Pointer DMA** | sprite, audio and disk pointers | **done** |
| **Sprite DMA** | the sprite lists: the vertical comparison and the writes to Denise | **done** — 1083 cells / 199 flops |
| **Copper** | MOVE, WAIT, SKIP; CDANG and BFD | **done** — 509 cells / 143 flops |
| **Blitter** | 3 sources, any boolean function, shifts, masks, modulos, fill, line | **done** — 3850 cells / 417 flops |
| **the chip** | `agnus8367.sv` | **done** |

## The numbers that fall out of the frame rate

A PAL line is **227 colour clocks** and a PAL frame **312 lines**: at
3.546895 MHz that is 50.08 Hz, which is where the Amiga's 50 Hz comes
from. NTSC is **227.5 by 262**: at 3.579545 MHz, 60.06 Hz. The half is
real — NTSC lines alternate between 227 and 228 — and it is why NTSC
machines have a slightly wobbly left edge that PAL ones do not.

The testbench counts colour clocks per frame and checks the total, so
both dimensions are pinned by a figure derived from the frame rate
rather than from the implementation.

**LOF**, the long-frame bit, is how interlace works: alternate frames
get one extra line so the second field's scanlines fall between the
first's. It lengthens a frame **only when interlaced** — software can
set it through VPOS without changing a non-interlaced frame's length.

**The horizontal counter is in colour clocks**, so VHPOSR reports it
directly. An earlier version here reported `h[8:1]`, dividing by two a
second time, and the copper's position comparison then disagreed with
the counter by a factor of two. Worth stating because the datasheet's
"H8..H1" naming invites exactly that mistake.

## DMA time slots

From the Hardware Reference Manual, quoted as counts per horizontal
line:

| Client | Cycles |
|---|---|
| memory refresh | 4 |
| disk DMA | 3 |
| audio DMA | 4 (one per channel) |
| sprite DMA | 16 (two per sprite) |
| bitplane DMA | 80, in the display window |

And the priority order, also quoted:

> Disk, audio, display, and sprite DMA share the highest priority.
> Display DMA outranks sprite DMA in certain conditions. The Copper
> comes next. The blitter is below the Copper. The 68000 has the lowest
> priority.

**UNVERIFIED: which colour clock each group sits on.** The manual gives
the counts in text and the positions only in Figure 6-9, which is an
image; published slot numbers differ between sources because they
disagree about where the horizontal counter starts (minimig's is offset
by four colour clocks from the manual's). So the positions are
**parameters** with a self-consistent layout that matches the documented
counts, and the absolute numbering needs Figure 6-9 or a logic analyser
to settle. Software never sees these numbers directly; what it sees is
the copper's beam comparison.

Every dedicated slot is on an **even** colour clock, which leaves the
odd ones for the 68000. That is the behaviour that makes a 4-bitplane
lores display cost the CPU nothing and a 6-bitplane one halve it.

**"Display DMA outranks sprite DMA in certain conditions"** is not
vague: the bitplane slots are wherever the **data fetch window** says,
with no base of their own, so with DDFSTRT early enough the fetch window
overlaps the sprite slots, the bitplanes take them, and the sprites lose
their data. A wide display costs you sprites, and that is the mechanism.
An earlier version here bounded the bitplane region below by a
parameter, which made the overlap impossible and the documented priority
unreachable by any test.

**BLITHOG** (DMACON bit 10, "blitter nasty"): set, and the blitter keeps
every available cycle; clear, and it releases one once the CPU has been
denied three in a row.

**Memory refresh takes its slots whatever DMACON says** — the DRAM needs
them even with every DMA channel disabled. Beyond reserving the slots
this implementation does nothing with them: there is no RAS/CAS
generation, because an FPGA recreation talks to a memory controller
rather than to DRAM directly.

## The two windows

This is the part that confuses people, and getting it wrong gives a
display that is the right size in the wrong place.

* **DIWSTRT/DIWSTOP** — the *display* window: where Denise may put
  pixels. In screen coordinates, and it decides how big the picture
  looks.
* **DDFSTRT/DDFSTOP** — the *data fetch* window: where Agnus fetches
  bitplane words. It must start **earlier** than the display window,
  because the shifters need loading before anything can be shown.

The usual values are DIWSTRT `$2C81` and DDFSTRT `$0038`, and the gap
between them is not slack — it is the pipeline.

**The +256 rule on DIWSTOP:** the stop register holds only eight bits
per axis, so the hardware supplies the ninth — always 1 horizontally,
and the **complement of bit 7** vertically. That is why a window can
stop at line 312 with an 8-bit register, and why DIWSTOP values look
arbitrary.

**The modulos** (BPL1MOD for odd planes, BPL2MOD for even) are added to
each pointer at the end of every **displayed** line, which is how a
bitplane can be wider than the display and how hardware scrolling
works. They are **byte** offsets added to **word** pointers, so the step
is half of them.

**BPL1DAT is fetched and written last** in each pass, because Denise
loads every bitplane shifter when BPL1DAT is written. `agnus_bpldma`
counts the planes down for exactly that reason.

## The sprites

Denise draws them; **Agnus runs them**. Each sprite is a list in memory
— a position word, a control word, then two words of data per line, then
the next entry — and `agnus_sprdma.sv` walks it: two DMA slots per
sprite per line, with the fetched words written over the RGA bus into
Denise's SPRxPOS, SPRxCTL, SPRxDATA and SPRxDATB.

Which pair of registers a line's two words go into is the whole
mechanism, and it is a vertical comparison:

```
if vertical blank, or this line is VSTOP:   stop the data
else if this line is VSTART:                start the data

if the last line of vblank, or this line is VSTOP and not in vblank:
                                 the words are SPRxPOS and SPRxCTL
else if the data is running:     the words are SPRxDATA and SPRxDATB
```

So **a sprite's list is self-describing**: the control words say where
it starts and stops, and when it stops the next two words fetched are
the *next entry's* control words. One sprite channel can therefore show
several sprites down the screen, which is how an Amiga game gets more
than eight objects out of eight sprites.

**VSTOP takes precedence over VSTART**, and that is load-bearing: a
sprite whose VSTART is at or behind the beam never starts, and the
engine waits for VSTOP instead. It is how software disables a sprite
without turning DMA off — point it at a list whose positions are already
past. The testbench checks it on the line *after* a list whose VSTART
and VSTOP are equal, because on that line itself both readings fetch the
same pair of registers.

**The list is picked up on the last line of vertical blank.** That is
the only line on which POS and CTL are fetched without a VSTOP match,
and it is why a program that enables sprite DMA mid-frame gets nothing
until the next one.

**A sprite's vertical position is nine bits** and SPRxPOS holds eight:
bit 2 of SPRxCTL is VSTART's ninth bit and bit 1 is VSTOP's. Without
them a sprite could not be placed below line 255.

**The engine watches register writes too**, because software and the
copper write SPRxPOS and SPRxCTL as well — a write to SPRxCTL while a
sprite is running changes its VSTOP. A write to SPRxDATA is *not* a
position, which a decode one address bit short would get wrong, and
then a program writing sprite data would move its own sprite up the
screen.

Source: the algorithm is from the notes at the top of minimig's
`agnus_spritedma.v`, which were worked out from hardware. The Hardware
Reference Manual describes the sprite list from software's side and
leaves the engine's rules to be inferred.

## The copper

MOVE, WAIT and SKIP, two words each, fetched in the copper's own DMA
slots. The corners are where all of it lives:

* **CDANG** (COPCON bit 1) — the copper may write `$080` and up always,
  `$040`–`$07E` only with CDANG, and **never** below `$040`. Note that
  DMACON at `$096` *is* copper-writable, being above `$080`, which is
  how a list turns bitplane DMA on and off mid-screen.
* **BFD** (bit 15 of a WAIT's second word) is "blitter finished
  **disable**": with it **clear** the wait *also* waits for the blitter.
  The sense is the opposite of what the name suggests, and it is a
  classic source of copper lists that hang.
* **the vertical mask's top bit is forced to 1**, so the whole vertical
  byte is compared. Without that, a wait for line 200 issued at line 100
  would release immediately, because `100 & $7F` is already past
  `200 & $7F`.
* a wait lands on an **even** colour clock and cannot name a line above
  255 — the HP field is seven bits and vpos[8] takes no part. Both are
  properties of the chip.
* **the vertical blank restarts the list from COP1LC**, which is why a
  copper list runs every frame without being told to.

## The blitter

Three source channels, one destination, an arbitrary boolean function of
the three, barrel shifts on two of them, first/last word masks, modulos,
and descending mode.

**The minterms are the whole point.** BLTCON0's low byte is a truth
table over the A, B and C bits: `$F0` is "A", `$CC` is "B", `$AA` is
"C", `$3C` is "A XOR B", and the familiar cookie-cut blit is `$CA`.
There is no fixed set of operations — any function of three inputs is
one register write. The testbench sweeps **all 256**, because a core
that indexed the table with the bits in the wrong order gets the common
ones right by symmetry and the rest wrong.

**Writing BLTSIZE is the trigger.** There is no go bit.

**BZERO** is set while every word the blit produced was zero, which
software uses as a collision test: AND two shapes and see whether
anything was left. It counts what was **written**, which means after
the fill — a fill can turn an all-zero minterm result into a solid
word, and a core that took BZERO before it would report "nothing there"
about a word it had just filled.

## Fill mode

**FILL turns outlines into solid shapes**, and it is one XOR chain:
each bit of the result is XORed with everything to its right, so a set
bit toggles the fill state and the state is what comes out.

| BLTCON1 | | |
|---|---|---|
| bit 4 | **EFE** | exclusive fill: the chain itself |
| bit 3 | **IFE** | inclusive fill: the chain OR the original bits |
| bit 2 | **FCI** | the carry into the first word of each line |

Inclusive fill keeps the outline; exclusive fill does not, so the bit
that *closes* each span is left clear.

**The chain runs bit 0 upwards and word to word, which is why a fill
blit has to be DESCENDING.** Descending is what walks the words right
to left, and the carry then flows the same way as the bits within a
word. Nothing here enforces it — the real chip does not either, and a
fill in ascending mode produces the streaks every Amiga programmer has
seen once.

**FCI is reloaded at the start of each line**, so each line of a shape
fills independently. That falls out of the first-word selector rather
than needing a reload at the end of a line as well: an earlier version
had both and the mutation that removed one could not be made to fail.

## Line mode

The blitter draws lines, and the arrangement is the thing worth
understanding: **channel A's pointer is the error accumulator.** Nothing
else in the chip has a spare adder, so the one that walks a pointer
through memory walks an error term instead, and its sign — **bit 15 of
the pointer**, not bit 20 — decides each pixel's move.

Software therefore sets BLTAPT to `4*dy - 2*dx`, BLTAMOD to
`4*(dy - dx)` and BLTBMOD to `4*dy`, which is why line mode uses three
registers that have nothing to do with their names. Each pixel adds one
of the two modulos depending on the sign: Bresenham, with the
subtraction folded into what software put in the modulo.

**The always axis and the sometimes axis.** One coordinate changes on
every pixel and the other only when the error term says so. In BLTCON1:

| bit | | |
|---|---|---|
| 6 | **SIGN** | the accumulator's initial sign |
| 4 | **SUD** | "sometimes up or down" — the Y axis is the sometimes axis |
| 3 | **SUL** | which way the sometimes axis goes |
| 2 | **AUL** | which way the always axis goes |
| 1 | **SING** | one dot per horizontal row |

Those three direction bits are the octant number, and the always/
sometimes split is why one adder can draw a line in any direction.

Four cycles per pixel — the accumulator, the read, a free cycle while
the data propagates, and the write — and three further oddities, each
of which the testbench pins by setting the *other* register wrong:

* **the first pixel is written through channel D's pointer** and every
  one after it through C's, which is why software sets both to the same
  word;
* **the row step is channel C's modulo**, on both axes. D's is not used
  at all;
* **the word pointer only moves when ASH wraps out of the word**, which
  is the only time a line crosses into the next word.

**ASH is a register, not a field**: line mode walks it one step per
pixel, and BSH with it — the texture in BLTBDAT rotates one bit per
pixel, so a dotted line is dotted along its length and not along the X
axis.

**ONE DOT MODE** (SING) draws a single pixel per horizontal row, which
is what a line needs if it is going to be filled afterwards: two pixels
on the same row would give the fill two edges to toggle on and the
shape would come out hollow.

**A line is never filled.** EFE and IFE are SUD and SUL in line mode
and most lines have one of them set, so two separate things say so —
the fill enables are gated, and line mode's write path takes the
minterm's output directly.

The line mode here is taken from minimig's blitter, which is in turn
the manual's algorithm; the octant assignment is a convention and not
something that follows from anything, so it is quoted rather than
re-derived. The testbench checks it two ways: against an independent
model of the arithmetic written in C, pixel for pixel over six
directions, and geometrically — one pixel per column, starting and
ending where the line was asked to, every step one column across and
never back up — which is true of any correct line whatever the
arithmetic.

## What is not implemented

Recorded here rather than left to be discovered. Each carries a named
lint waiver in `rtl/amigachips.vlt`.

**DRAM refresh** reserves its four slots and generates no RAS/CAS — see
above.

**ECS Agnus features**: 1 MB and 2 MB chip RAM, the productivity and
super-hires modes, and the chip identification in VPOSR bits 14..8
(which read zero here, as on OCS).

## Fat Agnus — 8370 / 8371

`agnus_fat.sv`: the same Agnus with three things bolted on, which is
what the A500 and A2000 shipped. Status: **core and pads** — 25
checks, 16 mutations, 9614 cells / 1394 flops; pads in
`agnus_fat_pins.sv`.

| Addition | What it is |
|---|---|
| **a DRAM controller** | /RAS, /CAS, /WE and a 10-bit multiplexed address, so chip RAM is plain DRAM with no glue |
| **clock generation** | the colour clock and the CPU clock divided from the 28 MHz crystal, as pins |
| **a chip identification** | VPOSR bits 14..8, zero on OCS |
| **a chip RAM size** | an address mask, so a 512 KB part wraps |

**The address is latched for the whole DRAM cycle.** It has to be: a
bitplane pointer advances when Agnus is *granted* its slot, not when
the memory cycle finishes, so the address on the wire changes part way
through the cycle. A controller that reads it live presents the row of
one word and the column of the next, and the DRAM reads a word nobody
asked for — once per fetch, so the picture is wrong everywhere rather
than in one place.

**/RAS must fall with the row still presented.** A DRAM samples the row
on the falling edge of /RAS, so the row has to be stable *across* that
edge. Driving the address and the strobe on the same clock edge is a
setup-time violation: it simulates perfectly and fails on a board. That
was the first implementation here, and it is why the state machine has
six states for what looks like a four-state job —

    D_IDLE -> D_ROWSET -> D_ROW -> D_COL -> D_CAS -> D_PRE
              row out     /RAS    col out  /CAS     both high

The same bug was in `ramsey.sv` and was fixed there at the same time.
The testbench now checks the address on the clock *before* the strobe
fell, which is the only form of the check that catches it.

**The chip RAM wrap is a real behaviour, not a safety net.** On a
512 KB part address $080000 *is* $000000. A program written for a 1 MB
machine does not fail on a 512 KB one — it silently overwrites its own
screen, which is why `CHIP_RAM_512K` masks rather than ignores.

The 8372A and 8375 are the same die with more address lines and a
non-zero identification; they are separate roadmap entries because the
ECS display registers come with them.

## Open questions

1. **The DMA slot positions**, as above — the single most important
   thing in this chip still to confirm against Figure 6-9 or hardware.
2. **The sync pulse positions.** The line and frame lengths are solid;
   exactly which colour clock HSYNC starts on and which lines carry
   VSYNC are parameters with approximate defaults. They affect where the
   picture sits on a monitor, not whether the machine works.
3. **Where the display pipeline's delay puts the sprite comparison**
   relative to the playfield. Denise compares `hpos` against the 9-bit
   HSTART directly; whether that is the right phase will only be
   settled by running the two chips together against real timings.
