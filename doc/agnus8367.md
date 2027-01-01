# 8361 / 8367 Agnus — the address generator

Status: **done** — core, pads and the pin numbering — all six blocks done and wired
together as a chip. Verified in
simulation only. OCS Agnus (8361 NTSC / 8367 PAL); Fat Agnus, ECS Agnus
and AGA Alice are separate entries in the roadmap.

Pads: `rtl/agnus8367/agnus8367_pins.sv`, and `agnus_fat_pins.sv` for the
Fat Agnus below — the electrical layer **and the pin numbering**, from
the Hardware Reference Manual's Appendix J. See [pads.md](pads.md). The
data pins are driven three ways here (an RGA register write, a chip RAM
write, a read of one of Agnus's own three registers) and the wrapper's
header says in which order and why; /HSY and /VSY are **bidirectional**,
with ERSY deciding which end drives them.

Agnus owns the chip RAM bus and the machine's sense of time. It counts
the beam, hands out one memory cycle at a time, holds every DMA pointer
in the machine, runs the copper and the blitter, and feeds Denise its
bitplane data. The CPU gets what is left over — which is why an Amiga
slows down when the display gets wide.

| Block             | What it is                                                                                  | Status                                                                                           |
| ----------------- | ------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------ |
| **Beam counters** | the two counters, sync and composite sync, VPOSR/VHPOSR, interlace, ERSY, the light pen     | **done** — 75 checks, 38 mutations, 314 cells / 42 flops                                         |
| **DMA allocator** | DMACON and the time-slot arbitration                                                        | **done** — the manual's counts and priority order; 89 checks, 35 mutations, 249 cells / 13 flops |
| **Bitplane DMA**  | pointers, modulos, the display and fetch windows and their hardware limits                  | **done** — 69 checks, 29 mutations, 2150 cells / 208 flops; AGA build 25 checks, 13 mutations    |
| **Pointer DMA**   | sprite, audio and disk pointers                                                             | **done** — 27 checks, 10 mutations, 1189 cells / 340 flops                                       |
| **Sprite DMA**    | the sprite lists: the vertical comparison, the fetch width and the writes to Denise         | **done** — 49 checks, 29 mutations, 1403 cells / 223 flops                                       |
| **Copper**        | MOVE, WAIT, SKIP; CDANG and BFD                                                             | **done** — 36 checks, 14 mutations, 509 cells / 143 flops                                        |
| **Blitter**       | 3 sources, any boolean function, shifts, masks, modulos, fill, line, the ECS size registers | **done** — 108 checks run twice, 63 mutations                                                    |
| **the chip**      | `agnus8367.sv`                                                                              | **done** — 50 checks, 41 mutations, 10559 cells / 1467 flops                                     |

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

| Client         | Cycles                    |
| -------------- | ------------------------- |
| memory refresh | 4                         |
| disk DMA       | 3                         |
| audio DMA      | 4 (one per channel)       |
| sprite DMA     | 16 (two per sprite)       |
| bitplane DMA   | 80, in the display window |

A disk READ writes memory in the disk slot: Paula's word (`dsk_dout`, her
DSKDATR) at DSKPT, with `dsk_wr` saying which way the disk DMA runs. This
core used to read in every disk slot, so a floppy read put nothing in
memory; `tb_agnus8367.cpp` now checks both directions. On the real chip
the word crosses the data bus; the pad layers tie the port off.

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

**Settled: which plane each BITPLANE slot fetches.** Counted from the
fetch unit's start (DDFSTRT), the slots of a lores unit belong to planes
8, 4, 6, 2, 7, 3, 5, 1 and those of a hires unit to 4, 2, 3, 1; a plane
that is not enabled leaves its slot free, and a wide fetch's unit has
the planes in its first eight slots (WinUAE's `cycle_sequences`,
custom.cpp). So BPL1, whose write loads Denise's shifters, is always the
last, and where a playfield appears does not depend on how many planes
it has. This core took the first free slots until 9 Dec 2026, which put
a one-plane lores screen fourteen pixels left of its window; the
compliance test acct measured it on the AS02 A4000 build with a sprite
and CLXDAT (a sprite at HSTART $81 + 100 now collides with playfield
column 100 at DDFSTRT $38). The positions of the unit itself against
the line, and of the fixed slots, remain as above.

**Settled: the PARITY of each client, relative to the others.** Three
sources agree, and none of them depends on where the counter starts:

* The HRM, chapter 2 ("The Copper is a two-cycle processor"): the copper
  "requests the bus only during odd-numbered memory cycles. This
  prevents collision with audio, disk, refresh, sprites, and most low
  resolution display DMA access, all of which use only the
  even-numbered memory cycles." Figure 6-11 (six lores planes) puts
  planes 4, 2, 3, 1 on offsets 1, 3, 5, 7 of the unit and 6, 5 on 2, 6.
* minimig (`agnus.v`): the fixed DMA in one slot of its four, the copper
  in the other parity's; `agnus_bitplanedma.v` starts the unit on the
  copper's parity, so planes 4, 2, 3, 1 land on the fixed DMA's.
* WinUAE: `cycle_sequences` (8, 4, 6, 2, 7, 3, 5, 1), and the copper
  only on one cycle polarity (`COPPER_CYCLE_POLARITY`).

So refresh, disk, audio, sprites and lores planes 1-4 share ONE parity;
the copper and planes 5-8 have the other. (The HRM's absolute labels
contradict each other -- chapter 6 gives the 68000 the even cycles --
so only the relation is taken.) In this core DDFSTRT is even, so lores
planes 1-4 are on **odd** colour clocks; the fixed slots are therefore
on odd clocks too (refresh 1, 3, 5, 7; disk 9, 11, 13; audio 15-21;
sprites 23-53) and the copper is granted only **even** ones. Paula's
DMAL (`paula_dmal.sv`) uses the same positions. Hires follows: planes 2
and 1 are on the fixed parity, 4 and 3 on the copper's, so two hires
planes cost the copper nothing and four take every slot.

Until 25 Dec 2026 the fixed slots were on even clocks and the copper on
odd ones -- planes 1-4's parity -- so with four or more lores planes the
copper got NO slot in the fetch window. The Settlers on the smol68k
A3000 (six lores planes, DDFSTRT `$30`) writes BPL1MOD/BPL2MOD at the
start of line 40; the copper made no progress from h `$30` to `$D4`, the
modulo landed after Agnus had applied the old one, and every later line
was fetched 120 bytes off. `tb_agnus8367.cpp` runs that list's shape and
counts MOVEs in the window: 34 with no display, 34 with four planes, 17
with six (one per eight colour clocks); `tb_agnus_dma.cpp` counts the
copper's slots per plane count, lores and hires.

**UNVERIFIED against hardware: the positions within a parity.** Which
odd clock refresh starts on, and so where the whole fixed group sits
against DDFSTRT, is still the absolute numbering above; only the parity
relation is pinned by documents. No board has been measured.

**The bitplanes are not "every clock of their parity".** A word period
is eight colour clocks in lores and four in hires, and within it each
plane has ONE slot (the order above). So one to four lores planes cost
the copper and the CPU nothing and five or six take the even clocks
they were using, which is where the published "six planes halve the
68000" comes from. Before the order was modelled this granted EVERY
spare clock to the bitplanes, which fetched four times the words a
one-plane screen needs and tore Workbench into diagonal stripes.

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

**"Every available cycle" includes the one between two of its own.** The
blitter asks for a slot, is granted it on a colour clock, and asks for the
next once the memory has answered. The DRAM controller under the ECS Agnus
answers on the sixth clock of the eight, so a request that went up three
clocks after the answer (the sequencer's LATCH and PAD states, then the
read's own) missed the next colour clock, and for that clock the blitter was
silent and the CPU was granted it -- BLTPRI or not. Elfmania sets BLTPRI
and reads chip RAM so that its CPU waits for the blit it has just started;
the CPU went straight through and wrote the next blit's BLTCON0, BLTAPT,
BLTDPT and BLTSIZE into the middle of this one (bobs from half-written
pointers, a copper list overwritten, a game that stops getting its
interrupts). Found on 30 Dec 2026 on the smol68k A3000 (`tb_a3kcard` with a
ROM that replays the game's two back-to-back A to D blits: 18 of 18 right
after, 0 of 18 before). Two changes, both in the blitter and the allocator:
the sequencer now asks for the next word's first cycle on the edge that
latches the last (an A to D blit takes two colour clocks a word through the
DRAM controller, as it does through an ideal memory and on the real chip,
where it was three), and `blt_want` -- "I am between two bus cycles of my
sequence" -- keeps a slot it has not yet asked for from the CPU, so a memory
that answers on the seventh clock still cannot let the CPU in. The
blitter's own idle cycles (the first word's D slot, the HRM's padding, line
mode's free cycles) are not claimed and stay the CPU's.

**Memory refresh takes its slots whatever DMACON says** — the DRAM needs
them even with every DMA channel disabled. Beyond reserving the slots
this implementation does nothing with them: there is no RAS/CAS
generation, because an FPGA recreation talks to a memory controller
rather than to DRAM directly.

**A CPU register write never loses to a DMA write.** One write a clock
goes through the register bus, and the copper, the bitplane fetch and the
sprite engine each write in a DMA slot. On the real chip the CPU reaches a
register only in a slot of its own, so the two never meet; a host that
offers a write in any clock can, and the bus mux used to give that clock
to the DMA write and drop the CPU's without a trace (the AGA audit's
item 19). Such a write now waits in a four-entry queue and goes in the
first clock no DMA write uses, in order, ahead of any later CPU write.
Four covers the longest run of DMA writes, an FMODE 3 fetch's four words
on four clocks. A host that writes every clock for longer must watch
`rga_we`, as the A4000 build does (it holds both reads and writes off a
DMA write's clock). Reads are not queued: a read in a DMA write's clock
is decoded against the DMA write's address. `tb_agnus8367` sweeps a CPU
write over every clock of a copper list of MOVEs (23 of 96 were lost
before) and `tb_agnus_alice_wide` offers six in a row into a four-word
fetch.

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

### The two windows are in DIFFERENT UNITS

This is the thing that cost a day, and nothing fails loudly when it is
wrong: the picture is simply the wrong width, and every check that
compares *addresses* rather than *positions* still passes.

* **DIWSTRT/DIWSTOP's horizontal fields are in LORES PIXELS.** The
  standard values are `$81` and `$C1`, which with the +256 rule is 129
  to 449: **320 lores pixels**, the standard display width, exactly.
  Nothing else makes that arithmetic come out.
* **DDFSTRT/DDFSTOP are in COLOUR CLOCKS** — two lores pixels each. The
  standard `$38` to `$D0` is 152 colour clocks; a lores word is 16
  pixels and so 8 colour clocks, which makes it 19 fetches plus the one
  that starts at DDFSTOP: **20 words a plane, 320 lores pixels**. Again
  the only reading that fits.
* **And the beam counter is in colour clocks** (see above, and VHPOSR
  reports it directly).

So the *display* window has to be scaled to the counter and the *fetch*
window does not. It also reproduces the relation every Amiga programming
book gives — `DDFSTRT = (DIWSTRT - 17) / 2` — because 56 colour clocks
is lores pixel 112, seventeen pixels before the window opens at 129.

**This core had it the other way round.** It compared the display
window's lores pixels straight against the colour-clock counter and
doubled the fetch registers to match, so both windows sat twice as far
right as they belong: a standard display ran from colour clock 129 to
the end of the line instead of from 64 to 224 — 97 colour clocks of
picture where there should be 160, with the right-hand third of every
screen off the end of the line. `tb_agnus_bpldma.cpp` now names the
positions in both units at every edge, and two mutations put the old
scaling back.

**A consequence worth knowing:** with DDFSTOP a colour clock rather than
twice one, the fetch window now **closes inside the line**, where before
it ran off the end and was closed by the line itself. So a wide fetch in
progress when the window closes has to finish anyway — half a 64-bit
fetch is a plane holding two of its four words and 32 pixels of the
previous line, once a line, at the right-hand edge.

It does, and **not because the fetch engine keeps asking**: the chip
level holds the memory selected for the whole of a wide fetch
(`c_bpl <= c_bpl & bpl_dma_more`), so the words arrive whatever the
window is doing. A term in the request as well was written, tried, and
removed — it was the same decision twice and no mutation could
contradict it. `tb_agnus_alice.cpp` tests the property with DDFSTOP
deliberately off a fetch boundary, which is the only way to see it:
`$D0` happens to fall between fetches.

(Since the window end was corrected to the end of DDFSTOP's **group**
— below — that case is no longer reachable in simulation: the last
slot of the window comes several colour clocks before the window
shuts unless eight lores planes are on, and eight planes of 64-bit
fetches overrun this model's 16-bit memory interface. The guarantee
stays in the RTL because the real part has a 32-bit bus and does
reach it; `tb/mutants-agnus_alice.sh` records why its mutation was
retired.)

### Where the fetch window ENDS, which is not where DDFSTOP says

DDFSTOP names a colour clock, but the fetch does not stop on it: it
stops at the end of the **word period** that colour clock is in — the
eight-clock group in lores, the four-clock group in hires. The
standard hires screen is `DDFSTRT=$38, DDFSTOP=$D8`, and $D8 is the
FIRST clock of its group, so a window that shut on $D8 would lose the
whole last fetch.

And hires gets **one group more than the arithmetic suggests**. The
published word counts are not symmetrical:

|       | words per plane per line      |
| ----- | ----------------------------- |
| lores | `(DDFSTOP - DDFSTRT) / 8 + 1` |
| hires | `(DDFSTOP - DDFSTRT) / 4 + 2` |

`$38` to `$D8` is 21 lores words or **42** hires words, not 41. The
`+ 2` is why `ddf_last` adds a group in hires and `+ 1` is why lores
does not, and the same extension applies to the HARDWARE limit at
`$D8`, which is the same position and the same group.

A core that stopped a group early fetched 41 words for a 42-word
screen, and because the pointer is left where the fetch finished,
every line started one word further back than the last: Workbench
came out as a picture sheared one word to the right on every
scanline. That is what the emulator showed, and it is the clearest
example in this project of a defect that no self-checking testbench
had the geometry to notice — the testbench was asking whether the
window ended where the core said it did.

### A wide fetch is a wide group

FMODE makes a bitplane fetch two or four words on an AGA part, and the
point of it is **fewer slots, not more data**: a 64-bit fetch covers
four word periods of screen at once, so a plane needs a slot a quarter
as often. The fetch unit is therefore

|       | colour clocks per fetch |
| ----- | ----------------------- |
| lores | `8 × words`             |
| hires | `4 × words`             |

and the slot allocator has to know it. It cannot see FMODE, so
`agnus_bpldma.sv` hands it the width and the window's start, exactly
as the chip level hands it BPU and HIRES. Three rules come with it,
and an emulator running two real screens is what settled all three:

* **the units are counted from DDFSTRT**, not from the start of the
  line. Kickstart asks for DDFSTRT `$38` with 64-bit fetches, which
  is not a multiple of sixteen;
* **DDFSTOP and the hard limit bound where a fetch may START**, and
  one that has started runs to the end of its unit;
* **the planes of a wide fetch take consecutive colour clocks.** The
  even-first order above is what keeps a 68000 alive through a
  four-plane lores display, and it only makes sense for a fetch that
  is one memory cycle.

The oracle is each screen's **modulo**: a guest sets it to make up the
difference between the words it expects to be fetched and the stride
of its bitmap, so a core that fetches a different number leaves the
pointer in the wrong place and shifts every line after it. An AGA
Workbench (two planes, `$38`–`$D8`) expects **44 words a plane** and a
CD32's animation (eight planes, `$28`–`$D8`) expects **48**; both come
out, and both screens are right in the emulator. With the group left
at one word, the Workbench fetched 128.

### The request is the window, in the same colour clock

`dma_req` used to be registered — the window was sampled and the
request came out on the next clock. That cost a word a line: DDFSTRT
opens the window ON a group boundary, the slot ranks are aligned to
the same boundary, and a request that arrives one clock late misses
that group's slot. Nineteen words where a standard screen fetches
twenty, on every line, for ever. On the real part the engine and the
allocator are the same silicon and there is no hand-off to delay; the
split is this project's, and the lag was an artefact of it. The
request is now combinational on the window (`display_window &
~line_end`), and a mutation puts the register back.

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

## The light pen

/LP (pin 37 here, 78 on a Fat Agnus) is an **input**: a light pen held
against the screen pulses it when the beam passes under the pen, and
Agnus **latches the beam position**. Software reads the latch through
VPOSR and VHPOSR — the same two registers as the live beam — and
BPLCON0's **LPEN** bit decides which of the two they report.

The latch is the whole mechanism and the reason it has to be in this
chip: by the time an interrupt handler reads the live beam position it
has moved on by hundreds of pixels, so nothing but a latch taken at the
pulse can say where the pen is.

What this core does, and what is a reading rather than a fact:

* the **falling** edge latches, watched on every master clock — a
  photodiode's pulse is not synchronised to the colour clock and can be
  several clocks long, and the position that means something is the one
  at the start of it;
* the **first** pulse of a frame is kept and the latch is re-armed at
  the start of the next frame. A pen fires once a frame by nature; a
  second pulse is a reflection. **The re-arming rule is this core's
  reading** — nothing found says when the real chip clears the latch;
* LOF and LOL are **not** latched: they say what kind of frame and line
  the machine is on now, not where the beam was;
* ECS adds BEAMCON0's **LPENDIS**, which disables the lot — see
  [agnus_ecs.md](agnus_ecs.md#lpendis-and-the-light-pen).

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

**Writing BLTSIZE is the trigger.** There is no go bit. A field of zero
is the LARGEST count: height 0 is 1024 lines and width 0 is 64 words.

**The ECS blitter has three more registers**, and the 8372A, the 8375
and Alice have them (`ECS` parameter, passed down from `agnus8367`):

|          |        |                                                                  |
| -------- | ------ | ---------------------------------------------------------------- |
| BLTCON0L | `$05A` | BLTCON0's low byte, the minterms, alone                          |
| BLTSIZV  | `$05C` | bits 14..0, the height in lines (0 = 32768)                      |
| BLTSIZH  | `$05E` | bits 10..0, the width in words (0 = 2048) -- **and the trigger** |

They were missing for a long time, and nothing here could have noticed:
no testbench wrote them, and qemu-amiga's notes list "the blitter's ECS
size registers" as left undone. Kickstart 3.1.4 uses all three on an
A4000 -- graphics.library's area fills and line drawing go through
BLTSIZV/BLTSIZH and BLTCON0L -- and running the chipset as one machine
under a 68040 (smol68k's A4000 build) drew the insert-disk screen with
every one of those blits silently not run: an outline where the Boing
ball should be, and the fill of the next shape spilling into a
rectangle. With them, the picture is the right one.

**The data registers run C, B, A** — `$070` BLTCDAT, `$072` BLTBDAT,
`$074` BLTADAT — and this core had them as B, A, C. Every blit that
takes a channel from its register rather than from memory used the
wrong one, which includes the commonest blit there is: a rectangle
filled from BLTADAT. The testbench had the same three names bound to
the same three wrong addresses, so all 256 minterms passed over a map
no program could use; it now writes the three ADDRESSES and asks which
channel moved. Counted out of `struct CUSTOM` in Linux's
`arch/m68k/include/asm/amigahw.h` from BLTCON0 at `$040`, which is the
habit this repository keeps learning: **count the struct, do not
transcribe it.** Found while wiring the chip into an emulator, where
QEMU's own register table disagreed.

**BZERO** is set while every word the blit produced was zero, which
software uses as a collision test: AND two shapes and see whether
anything was left. It counts what was **written**, which means after
the fill — a fill can turn an all-zero minterm result into a solid
word, and a core that took BZERO before it would report "nothing there"
about a word it had just filled.

**And in qemu-amiga the copper runs the display.** The emulator walks a
frame's worth of beam positions past the chip and journals every MOVE
with the line it happened on, which is what a renderer needs to replay
a list that changes the palette half way down the screen. It replaces a
C copper that executed the whole list at the vertical blank with every
WAIT considered satisfied, so horizontal effects did not render at all.

**What it costs was measured, not guessed**: a frame is 312 lines of
113 steps — two colour clocks a step, which is the chip's own
resolution, because a WAIT can only land on an even colour clock — and
`rtlbridge/test_copper.c` times that at about **3.7 ms a frame**, under
a fifth of a core at 50 Hz. The measurement is in the test so that the
next person to wonder does not have to guess either.

## Fill mode

**FILL turns outlines into solid shapes**, and it is one XOR chain:
each bit of the result is XORed with everything to its right, so a set
bit toggles the fill state and the state is what comes out.

| BLTCON1 |         |                                                |
| ------- | ------- | ---------------------------------------------- |
| bit 4   | **EFE** | exclusive fill: the chain itself               |
| bit 3   | **IFE** | inclusive fill: the chain OR the original bits |
| bit 2   | **FCI** | the carry into the first word of each line     |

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

**Fill mode costs an idle cycle a word when D is written and C is not
read** (-D, -BD, AD, ABD: 3, 4, 3 and 4 cycles against 2, 3, 2 and 3).
WinUAE's blitter has it ("fill mode idle cycle needed"), and a real A4000
measures it: 256 words of A to D descending with inclusive fill took 803
colour clocks (3.14 a word) against 645 without (acct `blit.time.fill`
and `blit.time.ad`). With C in use, or without D, fill adds nothing. The
per-word figure is what WinUAE and the measurement agree on; acct's
`blit.time.fill.{1x256,16x16,256x1}` would say whether there is a per-row
share as well, and have not been run on the real machine.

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

| bit |          |                                                           |
| --- | -------- | --------------------------------------------------------- |
| 6   | **SIGN** | the accumulator's initial sign                            |
| 4   | **SUD**  | "sometimes up or down" — the Y axis is the sometimes axis |
| 3   | **SUL**  | which way the sometimes axis goes                         |
| 2   | **AUL**  | which way the always axis goes                            |
| 1   | **SING** | one dot per horizontal row                                |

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

## ERSY: letting a genlock drive the counters

BPLCON0's **ERSY** bit hands the beam counters to an external source,
and what they then do is not guessable — it is chapter 15 of the
*A4000/A3000 Hardware Developer Notes*, "Genlock Interface Guidelines",
which "describes the reset mechanism of the Video Beam Counters on the
current version of the Agnus chip when an external device (i.e. genlock)
applies sync pulses on the HSY* and VSY* pins". The pins are
**bidirectional** on the Amiga video slot — /HSYNC on pin 22, /VSYNC on
26, both 47 Ω terminated — which is how a card drives them.

### The horizontal counter

|                                         | NTSC                                                         | PAL                                         |
| --------------------------------------- | ------------------------------------------------------------ | ------------------------------------------- |
| no reset at the end of a **short** line | the next line is a **long** line, as normal                  | (there are no long lines)                   |
| no reset at the end of a **long** line  | rolls over and is **held at count 00** until a pulse arrives | the same at the end of every line           |
| a reset at the end of a **short** line  | the next line is forced to be **short** too                  | —                                           |
| a reset at the end of a **long** line   | the next line is **short and starts at count 01**            | the next line **starts at 01**, skipping 00 |

**The asymmetry is the locking mechanism, and it is worth stating
plainly.** An externally reset line is **one colour clock shorter** than
a free-running one — 226 rather than 227 in PAL — because count 00 is
skipped; and a line whose reset is late is **arbitrarily longer**,
because the counter waits at 00. Between them the counter tracks any
source within a clock of its own rate, which is what genlocking is. A
core that started every reset line at count 00 would have neither
mechanism: it would free-run and the picture would creep against the
source.

### The vertical counter

* **interlaced**: the counter is reset to line 000 and **the long-field
  condition is set**, at the beginning of the next horizontal line.
  (The document gives horizontal count 02 for the long-field part.)
* **non-interlaced**: the counter is reset the same way and the field
  length follows whatever software last wrote to **FRAME** — so LOF must
  *not* be forced here.
* with no pulse at the end of a field, the counter rolls over and starts
  the other kind of field, as it does without ERSY.

### A held counter decodes no fixed slot

Every fixed DMA slot is decoded from the horizontal count, and a held
counter is stuck on count 00 -- which was a refresh slot in this core's
layout until the fixed slots moved to the odd clocks (25 Dec 2026).
Decoding slots from it refreshed on every colour clock and never
granted the CPU another cycle. The gate stays (a held count is not a
slot, whichever count it is), and the testbench holds the count at 01,
a refresh slot now, as well as at 00.

**Kickstart says that cannot be what a real Agnus does.** Kickstart 3.1's
graphics.library looks for a genlock by writing BPLCON0 = `$0102` (ERSY)
and reading VHPOSR 373 times to see whether the beam still moves (A4000
ROM, `$FAF9F2`-`$FAFA18`). Every Amiga without a genlock runs that probe
and returns from it, so the CPU keeps getting cycles while the counter is
held. Running Alice, Lisa, Paula and both CIAs as one machine under a
68040 (the smol68k A4000 build) found it: the first VHPOSR read after
the write waited for a CPU slot for ever.

So `agnus_beam` reports the hold (`held`) and `agnus_dma` decodes no
fixed slot while it is up. That is the least the evidence requires and
not a claim about the die: the slot positions are this chip's oldest
unverified fact (above), and minimig -- whose internal counter runs four
colour clocks ahead of the slot numbering -- holds on a count that has
no slot on it, so the question never arises there. Figure 6-9 or a logic
analyser decides between the two.

### The pulses are levels, not edges

§15.1 says the next line is short "if the counter reaches the end of a
long line **when the external HSY\* is asserted**", and §15.2 gives the
widths: the horizontal pulse is **at least eight hires pixels** (four
colour clocks) and the vertical one is **between half a line and a whole
line**, "asserted during the beginning of a horizontal line".

So a pulse is wider than the moment it acts on, and the counter asks
*is it asserted now?* at the line boundary. An edge-triggered
implementation looks more careful and is wrong: a pulse that began four
colour clocks before the end of the line has no edge left at the
boundary, so the reset is missed and the counter held instead — a
display that locks for one line in several and tears for the rest. This
core was written edge-triggered first and the testbench's
documented-width pulse is what caught it.

### What a genlock has to send

§15.3, for completeness, because it is what the testbench models:

|      | NTSC                                        | PAL                                  |
| ---- | ------------------------------------------- | ------------------------------------ |
| HSY* | every **two** lines (127.11 µs, 7.8671 kHz) | every line (63.99 µs, 15.625 kHz)    |
| VSY* | every two fields (33.36 ms, 29.97 Hz)       | every two fields (39.99 ms, 25.0 Hz) |
| XCLK | 28.63636 MHz                                | 28.375156 MHz                        |

Both pulses must be sent whether or not there is source video. "After
the VSY* reset pulse the next field will be an even field (long field)",
which is the behaviour above. The note on the system clock is worth
repeating: a genlock must also supply a line-locked XCLK, and "some PAL
genlock designers provide the Amiga's XCLK input with a 28.250 MHz clock
frequency. This is not recommended for proper Amiga operation!"

Nothing here generates XCLK — the clock is the board's and this core
takes a colour-clock enable — so the ERSY rules above are the whole of
Agnus's side.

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
what the A500 and A2000 shipped. Status: **done** — core, pads and the
pin numbering — 25 checks, 16 mutations, 9667 cells / 1395 flops; pads
in `agnus_fat_pins.sv`, whose header carries Appendix J's Fat Agnus
table.

| Addition                  | What it is                                                                               |
| ------------------------- | ---------------------------------------------------------------------------------------- |
| **a DRAM controller**     | /RAS, /CAS, /WE and a 10-bit multiplexed address, so chip RAM is plain DRAM with no glue |
| **clock generation**      | the colour clock and the CPU clock divided from the 28 MHz crystal, as pins              |
| **a chip identification** | VPOSR bits 14..8, zero on OCS                                                            |
| **a chip RAM size**       | an address mask, so a 512 KB part wraps                                                  |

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
