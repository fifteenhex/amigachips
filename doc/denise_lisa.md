# Lisa 391227 — the AGA display chip

Status: **done** — core, pads and the pin numbering — 71 checks, 55
mutations, 44 470 cells / 8 690 flops. Verified in simulation only.
`rtl/denise8362/denise_lisa.sv` is the tie-off; the behaviour is in the
Denise chain behind its `AGA` parameter, and the rest of the chip is
[Super Denise](denise_super.md) — every ECS feature is still here.

Pads: `rtl/denise8362/denise_lisa_pins.sv` — the electrical layer **and
the pin numbering** (PLCC-84, from the A4000 Rev B schematic), which
shows a **32-bit data bus** where this core has 16, and confirms ZD and
BLANK as real pins. See [pads.md](pads.md).

Denise again, with eight bitplanes, 256 colours out of a 24-bit palette,
and HAM8. In the A1200, the A4000 and the CD32; the half of AGA that
displays, where [Alice](agnus_alice.md) is the half that fetches.

## 24-bit colour, and the rule that keeps old software working

Each component is **8 bits**, written in two halves through the same
twelve-bit registers:

* with **LOCT clear**, a write sets the **high** nibble of each
  component *and the low one with the same value*;
* with **LOCT set**, it sets only the **low** nibble.

That first rule is the whole compatibility story. An OCS-style write of
`$FFF` becomes `$FFFFFF` and not `$F0F0F0` — white stays white instead
of going slightly grey, and every colour an older program sets lands
where it expects. A core that wrote only the high nibbles passes every
check that looks at the twelve-bit output and makes the whole machine
subtly dingy.

The twelve-bit output is still there, and is the top nibble of each
component: that is what an OCS or ECS part has on its pins, and it is
what every earlier testbench checks. The 24-bit output is what Lisa's
pins carry.

## 256 registers through 32 addresses

**BPLCON3's BANK field** (bits 15..13) picks which block of 32 a write
lands in, so software writes a bank number and then 32 colours, eight
times over. The testbench writes the *same address* in two different
banks with different colours and reads both back, because a core that
ignored BANK would have the second write land on the first's registers
and every check that used one bank would pass.

The bank applies to **reads** as well — AGA can read the colour
registers back, which is how a screen-grabber or a palette-saving tool
works at all, and a read that ignored the bank would dump bank 0 eight
times.

## Eight bitplanes

The fourth BPU bit is **BPLCON0 bit 4**, nowhere near the other three,
for the same reason as in [Alice](agnus_alice.md): by the time eight
planes were added, bits 11..8 were taken. Both chips have to know, and
both get it from the same place.

The two extra planes join the two playfields like the rest — plane 7 to
playfield 1 and plane 8 to playfield 2, each as the **top** bit of its
four-bit index. Swap them and a dual-playfield screen's two halves
exchange their deepest colours.

## HAM8

With eight planes and HOMOD. **The instruction is the other way up from
HAM6:** the code is in the index's bottom two bits and the value in the
top six, where HAM6 has the code at the top. A core that kept HAM6's
layout decodes an 8-plane HAM picture as noise.

| Code | Effect                                               |
| ---- | ---------------------------------------------------- |
| `00` | set all three components from the first 64 registers |
| `01` | hold red and green, replace **blue**'s top six bits  |
| `10` | hold green and blue, replace **red**'s               |
| `11` | hold red and blue, replace **green**'s               |

The six bits replace the **top** six of the component and the bottom two
are held with everything else, which is why HAM8 looks as good as it
does: a component creeps rather than jumping. (From minimig's HAM
generator; the layout is not guessable.)

HAM6 still works, and on AGA its four value bits go into *both* halves
of the component — so an OCS HAM picture looks the same on an AGA
machine.

## FMODE: the wide fetch

Lisa's shifters are **64 bits** wide, and that is what FMODE is for.
Alice fetches 16, 32 or 64 bits of each plane per slot and writes them
to BPLxDAT as consecutive words; Lisa assembles them into one shifter
load, so a load is 16, 32 or 64 pixels deep. See
[agnus_alice.md](agnus_alice.md#fmode-the-wide-fetch) for the fetching
half.

Two things have to be right and each is a check of its own:

* **the first word written is the leftmost pixels**, so a single-word
  fetch belongs at the *top* of a 64-bit shifter and not the bottom.
  The assembly shifts each new word in at the bottom and the load
  left-aligns by the fetch width.
* **the load happens on the last word of plane 1**, not the first. On
  the first, three quarters of the previous fetch would still be in the
  shifters.

The alignment is written against the shifter width and not against a
hard 64, because on a six-plane part the shifter is one word wide and
the alignment is then zero — a shift of 48 into a 16-bit register
empties it, which is what the OCS suite caught the moment this was
written the other way round.

### BPLCON1's eight-bit scroll

On Lisa each playfield's delay is eight bits in super-hires pixels:
PF1H = {bits 11..10, 3..0, 9..8}, PF2H = {15..14, 7..4, 13..12}. The old
four-bit field is the middle (lores pixels); the two bits above it reach
the 64 pixels a wide fetch needs, the two below are finer than a lores
pixel and count in hires and super-hires. A 16-bit part keeps only the
middle. Deluxe Galaga scrolls its playfield with $CC55 -- 53 lores
pixels, of which only 5 were applied.

### A wide load is shown on a fetch boundary

With FMODE 1..3 the shifters load once per fetch unit, and the real part
starts showing a load on a fixed grid of the beam, one unit apart, wherever
inside the unit the load fell (minimig's `extra_delay_f12`/`_f3` do the
same). graphics.library depends on it: an AGA Workbench is hires, FMODE 3,
DDFSTRT $38, BPLCON1 0 for a window at $81, four colour clocks earlier
than an OCS hires screen's $3C. Without it that screen sat 24 hires pixels
left of its window. `denise_bitplanes.sv` adds `(W_PHASE - beam) mod unit`
lores pixels at each wide load; the unit is 16 x the fetch width in pixels
of the resolution. `hpos` is in colour clocks, as for the sprites.
**W_PHASE = 0 is measured, not documented**: it is the value that puts the
Workbench 3.1 screen exactly in its window (smol68k's A4000, bitmap pixel 0
at the window edge, 0 pixels differing). FMODE 0 is unchanged.

### A super-hires wide unit starts on its first word

The grid is in colour clocks (DDFSTRT and the fetch unit both are) and
BPLCON1's delay is in super-hires pixels, so with a delay of 0 a
super-hires unit starts on a lores pixel boundary and pixel 4n is lores
pixel n. A real A4000 agrees: at FMODE 3 pixel 399 ends at sprite
position $0E3 and pixel 400 meets $0E4, at FMODE 0 the same at $0D7 and
$0D8 (acct `collide.shres.fm3.first400`, `.fm0.first400`). A four-word fetch written
one word a clock lands its last word three clocks after its first, and
in super-hires every clock is a pixel, so a unit loaded on that last word
showed three super-hires pixels late (two words: one late); lores and
hires strobes are too far apart to show it. Nothing needs to wait: pixel
16 is not due until sixteen clocks after pixel 0, and the other planes'
slots come before plane 1's in the unit. So in super-hires with FMODE 1..3
the shifters load when plane 1's FIRST word arrives and each later word is
placed where its pixels have shifted to by then. Measured in the A4000
build (`tb_chipset`, CLXDAT against a sprite): FMODE 3 pixel 400 moved from
three clocks into $0E4 to its start, FMODE 1 from one clock in. qemu-amiga
writes a whole fetch between two pixels, so its picture does not change.

### A hires wide unit starts on its first word too

A four-word unit written a word a clock lands its last word three clocks
after its first, and a hires pixel is two clocks: loaded on the last
word, a hires FMODE 3 unit was shown a hires pixel late against the
sprites. A real A4000 finds plane 1's first solid byte of an eight-plane
hires FMODE 3 screen (DDFSTRT $38, window $81) under four sprite
positions, $080..$083 (acct `lisa.hires8.fm3.lane0`: 4 lores pixels),
where this core found it under five, $080..$084. Real A4000 `lisa.*.phase`
(acct 4ba76a2): a lores sprite pixel covers hires pixels (2k, 2k+1) at
FMODE 0, 1 and 3 alike, so hires pixels 200 and 201 collide at one sprite
position and 202 and 203 at the next (FMODE 0 $0DC $0DC $0DD $0DD, 1 and 3
$0E4 $0E4 $0E5 $0E5); a single set pixel at an even index was under the
same position either way, which is why `collide.hires.fm3` agreed all
along. So a hires wide unit is streamed like a super-hires one: loaded on
plane 1's first word, its pixel 0 on that word's strobe. Lores strobes are
four clocks apart and hide it; FMODE 0 and 1 are one write and unchanged.
Measured in the A4000 chipset testbench (`tb_chipset pattern`, CLXDAT
against a sprite) and the card testbench (`tb/a4000/lisa-lane.sh`,
`lisa-phase.sh` in smol68k).

## FMODE 3..2: the wide SPRITE fetch

The other half of FMODE, and a separate field for a reason. A sprite is
**sixteen sprite-pixels wide whatever the width is**: at the
super-hires pixel rate each one is a quarter the width of a lores
pixel, so covering the same screen distance takes four times the data.
So a wide sprite is not a wider sprite — it is the same sprite drawn at
a finer rate, and the fetch supplies what that costs.

`denise_sprites.sv` is parameterised on the shifter width — 16 on OCS
and ECS, where there is no FMODE at all, and 64 here — and assembles
successive writes to SPRxDATA and SPRxDATB exactly as the bitplanes
assemble theirs. Alice sends them as successive writes to the same
register; see [agnus_alice.md](agnus_alice.md).

**The tap follows the width FETCHED, not the width of the register,**
and this is the one that has to be right. Words assemble
newest-at-the-bottom, so after a fetch of *n* words the first pixel
sits at bit *16n - 1* — which for a one-word fetch on a 64-bit build is
**bit 15 and not bit 63**. A core that always read the top of the
register would show every ECS-style sprite as 48 blank pixels followed
by its data, and nothing but a 64-bit build could see it: that is what
the first version of this did, and `tb_denise_lisa.cpp` caught it on
the first run.

The measurement is in **pixels shown**, which is the only thing that
can tell the widths apart: 16 with FMODE 0, 32 with either 32-bit code,
64 with FMODE $C — and 16 again when the width is written into the
**bitplane** field instead, because the two fields are separate.

A 16-bit build must ignore FMODE entirely rather than merely never
being given a wide fetch, since the register is writable by anything
that can reach $1FC; `tb_denise_sprites.cpp` checks that a sprite on
such a build is sixteen pixels with FMODE $C set.

## The sprites' palette offsets

**ESPRM and OSPRM** are BPLCON4's two nibbles, and they are the **high
nibble of a sprite's colour index** — so AGA's sprites can use any block
of sixteen colours instead of 16..31. A value of 1 *is* 16..31, which is
why BPLCON4 resets to `$0011` and why every part before AGA behaves as
though both were one. That is also why there is no separate OCS case in
the logic: the offsets are simply driven to one.

The **even** sprite of a pair takes ESPRM and the **odd** one OSPRM; an
attached pair takes OSPRM for both, because the pair is one sprite and
the odd one carries the attach bit.

**A write to BPLCON4 carries both halves.** Software setting BPLAM has
to preserve the low byte or its sprites move to colours 0..15 — which is
a real way to lose a mouse pointer, and is checked here in both
directions.

**SPRES** (BPLCON3 bits 7..6) is the sprite resolution, reported for the
clock generator in the same way as SHRES: what a sprite's pixel rate is
cannot be decided inside a chip that takes its pixel rate from outside.

## BPLAM and PF2OF

**BPLAM** (BPLCON4 bits 15..8) is **XORed** into the bitplane colour
index on its way out. That is how AGA moves a whole screen's colours
without rewriting the palette — and it is XORed, not added, which the
testbench pins with index 33 and BPLAM `$20`: XOR gives 1 and addition
gives 65. With index 1 the two agree, which is why the obvious check
proves nothing.

It applies to the **playfield** index only. A sprite's colours are not
part of the screen whose colours are being moved, and a core that moved
them too would make the mouse pointer change colour whenever a program
cycled its palette.

**PF2OF** (BPLCON3 bits 12..10) says where playfield 2's colours start
in a dual-playfield screen: 0, 2, 4, 8, 16, 32, 64 or 128. On OCS it is
fixed at 8, which is what limits a dual-playfield screen to eight
colours a side. The values are from minimig's table.

## CLXCON2: collisions over eight planes

CLXCON has six enable bits and six match bits and no room for more, so
AGA's two extra planes got a register of their own at `$10E`: bits 7..6
are ENBP8 and ENBP7, bits 1..0 are MVBP8 and MVBP7.

**And a write to CLXCON clears it** — the same compatibility trick
DIWHIGH uses. Software written before AGA sets CLXCON and gets what it
expects, whatever the program before it left in CLXCON2.

The two extra planes join the playfields they belong to: **plane 7 is
odd and plane 8 is even**, like every plane before them. Pinning that
needs one of them matching and the other not, which in turn needs
**dual playfield mode** — in single playfield mode the odd-plane match
additionally requires the even-plane match (the undocumented Rotor
behaviour, see [denise8362.md](denise8362.md#collision)), so a
deliberately mismatched even plane suppresses the odd match too and
there is no collision left to look at.

## The identification

`$07C` reads **`$00F8`**, where Super Denise reads `$FFFC`. An AGA
program that read `$FFFC` would decide it was on an ECS machine and
offer none of the AGA modes — so the two values matter as much as each
other, and the ECS suite checks its own.

## What is not implemented

Each is a recorded gap, and the lint waivers in `rtl/amigachips.vlt`
name them.

**The 32-bit data bus.** The pin table gives Lisa D0-D31, so AGA's wide
fetch is not only more cycles per slot — the path from chip RAM to Lisa
is twice as wide as Denise's. This core takes a 16-bit bus like every
other chip here, which means a 64-bit FMODE fetch arrives as four
register writes where the real part takes two. The shifter assembly
above is right either way; what differs is how many writes it counts.

~~**/BURST (58), WIDE (11), MDAT (20) and /MLD (21)**~~ — all four
are implemented, and two of them were read wrong here until the A4000
schematic was asked where the nets go rather than what they sound like.

**/BURST is the COLOUR burst**, not a memory burst. On sheet 10 the net
is in a group with BLANK, ZD, /HSYNC, /XCLKEN, ABLUE and /BCSYNC —
every one of them a video signal going to the encoder side of the
board. Burst in a video context is the reference a receiver
phase-locks its subcarrier oscillator to, sent on the back porch of
every line; without it a composite receiver has nothing to measure
chroma against and shows a monochrome picture. `denise_burst.sv` gates
it in a window after the line starts, suppressed through vertical sync
because the broad pulses carry no burst in either standard.

**MDAT and /MLD are a serial read of the board's option straps**, with
SCLK (22) as the clock. On sheet 16 MDAT comes from the QH pin of
**U976, a 74HCT166** — parallel in, serial out — whose parallel inputs
are **SOPT(7:0)** from **J975, a jumper block labelled OPTIONS**. So
MDAT is an input, /MLD and SCLK are outputs, and a 74HCT166 can only
be used one way round. The core loads once after reset and shifts eight
bits in, MSB first; jumpers do not move, so re-reading would be a waste
of a clock.

That one is worth recording as a method as well as a result: the part
number, the jumper block's label and the net names all agreed, which
is as close to a datasheet as a schematic gets. Guessing from "MDAT"
and "MLD" produced "a data/load pair for the external colour RAM",
which was wrong in both halves.

The testbench models the 74HCT166 on the other end of the wire rather
than watching the core's shift register — the same reason
`tb_akiko_cd.cpp` plays the CD drive.

The two are **separate blocks now**: `denise_burst.sv` is the colour
burst gate and every Denise has it, pin 18 on the 8362 and 58 here, so
the 8362 drives it too; `denise_opts.sv` is the strap reader and is
this board's and this chip's alone. They were only ever in one file
because they were read off the same schematic sheet.

## Area, and what the figure means

`make area` reports Lisa as tens of thousands of cells against Denise's
3 923, and most of the difference is the colour table: 256 entries of 24 bits is 6 144 bits, which the generic
synthesis builds out of flip-flops because it has no RAM to map them
to. On an FPGA it is one block RAM, and on the real chip it is a RAM
too — the 8362's 32 registers are flops and Lisa's 256 are not, which
is part of why AGA needed a new die rather than a bigger pad ring.

## Open questions

1. **What SPRES's four values mean exactly** — 00 is usually given as
   "follow the bitplanes", and the other three as lores, hires and
   super-hires. Reported, not acted on.
2. **Whether the 24-bit components are really written as two nibbles**
   of the same twelve-bit register, as modelled here from minimig, or
   whether AGA has a separate path for the low bits.
3. **Whether Lisa reads colour registers back through the same
   addresses** as the writes, which is what this does.
4. **The CD32's Lisa**, which is the same part as far as anything here
   knows.
5. **Super-hires with eight planes**, which the real machine refuses —
   the bandwidth is not there even with a 64-bit fetch. Nothing here
   enforces it.
