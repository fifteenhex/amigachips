# 8362 Denise — the display encoder

Status: **done** — core, pads and the pin numbering — all six blocks done and wired
together as a chip. Verified in
simulation only. OCS Denise; ECS Super Denise (8373) and AGA Lisa are
separate entries in the roadmap.

Pads: `rtl/denise8362/denise8362_pins.sv` — the electrical layer **and
the pin numbering**, from the Hardware Reference Manual's Appendix J,
whose mouse pins are incomplete and are flagged there. See
[pads.md](pads.md). An 8362 drives the
chip bus for exactly three addresses and leaves $07C alone, which is
what [Super Denise](denise_super.md#the-identification)'s detection
depends on.

A pixel pipeline. Bitplane data and sprite data arrive from Agnus, and a
12-bit colour comes out.

| Block | What it is | Status |
|---|---|---|
| **Bitplanes** | six shifters, BPLCON1 scroll, playfield assembly | **done** — 44 checks, 10 mutations |
| **Sprites** | eight sprites, arming, attach, the fetch width | **done** — 29 checks, 12 mutations, 1488 cells / 404 flops |
| **Priority** | who is in front: BPLCON2 | **done** — 23 checks, 8 mutations, 214 cells / 8 flops |
| **Collision** | CLXCON/CLXDAT | **done** — 18 checks, 9 mutations, 143 cells / 31 flops |
| **Colour table** | 32 colour registers, HAM, EHB | **done** — 17 checks, 8 mutations, 1483 cells / 408 flops |
| **Mouse** | JOY0DAT/JOY1DAT quadrature counters | **done** — 20 checks, 7 mutations, 302 cells / 52 flops |
| **Colour burst** | the BURST* gate, shared with Lisa | **done** — 8 checks, 7 mutations, 35 cells / 9 flops |
| **the chip** | `denise8362.sv`, with the colour burst gate | **done** — 41 checks, 21 mutations, 4209 cells / 1204 flops |

The pipeline is: planes and sprites → priority → a 6-bit colour index →
the colour table → RGB. Collision watches the same planes and sprites
but sits to one side of the path.

**Not here:** the beam counters, the display window, and every DMA
pointer — Agnus owns all of those. Denise is told when a pixel is due,
where the beam is (for the sprite comparison) and when a line starts
(which resets HAM's hold register).

The pad layer is `rtl/denise8362/denise8362_pins.sv`. Denise's
interface is the RGA bus plus a shared 16-bit data bus and the twelve
digital RGB pins -- the DAC is on the board, so nothing here is
analogue. The chip drives the data bus for exactly three addresses and
leaves $07C alone, which is what Super Denise's detection depends on.

## Bitplanes

| Offset | Name |
|---|---|
| `$100` | BPLCON0 — bit 15 HIRES, 14..12 BPU, 11 HOMOD, 10 DBLPF, 9 COLOR, 8 GAUD, 3 LPEN, 2 LACE, 1 ERSY, 0 ECSENA |
| `$102` | BPLCON1 — bits 7..4 PF2 scroll, 3..0 PF1 scroll |
| `$110`–`$11A` | BPL1DAT–BPL6DAT |

**Writing BPL1DAT is what starts a line.** Agnus writes the planes in
order and BPL1DAT last; that write loads every shifter at once. A core
that loaded each shifter as its own register was written would shear the
planes apart by a few pixels each, which looks like colour fringing on
vertical edges.

**Scroll needs a second shift register,** not a different tap on the
first. The pixel leaving the main shifter enters a "scroller", so the
bit that left *n* pixels ago is sitting at `scroller[n-1]` — a tapped
delay line, which is how the real chip does it. Tapping the main
shifter lower down cannot work: it shifts *towards* its output, so a
lower bit is one that has not arrived yet rather than one held back,
and with a single set bit in the word the tap never sees it at all.
That was the first implementation here and the scroll test caught it.

**The delay is in LORES pixels whatever the resolution**: a hires step
is two pixels and a super-hires step four, so the scroller is 60 pixels
deep, not 15. minimig's `denise_bitplane_shifter.v` selects the same way
(`scroll[7:2]` lores, `[6:1]` hires, `[5:0]` super-hires, of a value
whose bits 5..2 are BPLCON1's field). This core counted the field in the
current mode's pixels, so a hires screen sat half its scroll to the left;
Kickstart 3.1.4's insert-disk screen (hires, BPLCON1 = `$44`, DIWSTRT
`$95`) lost the first column of every line of its text to the window
edge when the A4000 build drew it.

Odd planes (1, 3, 5) take PF1's delay and even planes (2, 4, 6) take
PF2's, which only makes sense once you know about dual playfield mode —
where the odd planes are one independent playfield and the even planes
another.

## Sprites

| Offset | Name |
|---|---|
| `$140 + 8n` | SPRnPOS — 15..8 VSTART high, 7..0 HSTART bits 8..1 |
| `$142 + 8n` | SPRnCTL — 15..8 VSTOP high, 7 ATT, 2 VSTART low, 1 VSTOP low, 0 HSTART bit 0 |
| `$144 + 8n` | SPRnDATA — the low bitplane |
| `$146 + 8n` | SPRnDATB — the high bitplane |

Each sprite is 16 pixels wide and 2 bits deep: three colours plus
transparent. They work in pairs, which matters for colour and priority:
sprites 0,1 use colours 17–19; 2,3 use 21–23; 4,5 use 25–27; 6,7 use
29–31.

**Arming is the whole mechanism.** A sprite is armed by a write to
SPRnDATA and disarmed by a write to SPRnCTL — nothing else. Software
turns a sprite off by writing its control register, so a core that
armed on any write, or that never disarmed, shows a stuck sprite that
nothing can remove, and the usual way software removes one is exactly
the write being ignored.

The vertical comparison is Agnus's job — it decides which lines to
fetch sprite data on — so there is no VSTART compare here.

**HSTART IS IN LORES PIXELS, and `hpos` is in COLOUR CLOCKS** — two
lores pixels each. So the comparison is against HSTART's upper eight
bits, which is exactly the byte SPRnPOS holds, and the ninth bit — the
one in SPRnCTL — is the **odd lores pixel**: it moves the sprite half a
colour clock right, which is one pixel at the lores rate and two at the
hires one. That is why that bit is in a register at all, and why this
core holds the match for a pixel when it is set rather than starting at
once.

This module compared the whole nine bits against the colour-clock
counter until the units were worked through (see
[agnus8367.md](agnus8367.md#the-two-windows-are-in-different-units),
where the same mistake was in the display window), which put **every
sprite at twice its programmed position** and made anything past lores
pixel 454 unreachable — a sprite at the right-hand side of the screen
simply never appeared. `tb_denise_sprites.cpp` now names the beam in
lores pixels and converts, so the two halves of the arithmetic are
visible in one place.

**ATTACH lives on the ODD sprite of a pair.** Setting it joins the pair
into one 16-colour sprite indexing colours 16–31. The bit on the even
sprite does nothing. Reading it from the even sprite would give
16-colour sprites that only work if software sets the bit on the wrong
register, which no software does.

## Priority

`$104` BPLCON2 — bit 6 PF2PRI, bits 5..3 PF2P, bits 2..0 PF1P.

**Sprite pairs are the unit of priority,** and their order is fixed in
silicon: pair 0 always beats 1, then 2, then 3. That is why a game that
wants its player in front puts it on sprites 0/1.

**The playfield rule:** PF1P and PF2P each hold a number 0..7 saying
where that playfield sits in the chain. Sprite pair *g* is in front of
the playfield **if and only if g < P**. So P = 0 puts the playfield
behind every sprite and P ≥ 4 puts it in front of all of them. Off by
one here and a game's player disappears behind the scenery on one
priority setting and not the next, which looks like a game bug — so the
testbench sweeps all 32 combinations of pair and priority value rather
than sampling.

## Collision

`$098` CLXCON (write), `$00E` CLXDAT (read, **cleared by reading**).

CLXCON: bits 15..12 ENSP7/5/3/1 include the odd sprite of each pair;
11..6 ENBP6..1 choose which planes take part; 5..0 MVBP6..1 give the
value each enabled plane must have. A plane matches if it equals its
MVBP bit **or is not enabled at all** — a disabled plane is ignored
rather than required to be zero.

CLXDAT, with bit 15 always reading 1: bit 0 playfield 1 against
playfield 2; bits 1–4 odd planes against sprite pairs 0–3; bits 5–8
even planes against pairs 0–3; bits 9–14 the six pair-against-pair
combinations.

**An undocumented behaviour, reproduced deliberately.** In *single*
playfield mode the odd-plane match additionally requires the even-plane
match. That is in no documentation; it was worked out from the game
Rotor, and WinUAE's sources record it as the only known game that needs
it. It also fixes a helicopter crash in Spaceport and a stuck player
sprite in Archon. A chip that behaves "as documented" breaks those games
on real hardware.

## Colour table, HAM and EHB

`$180`–`$1BE` COLOR00–COLOR31, 4 bits each of R, G, B. **Write-only on
OCS Denise** — Super Denise and Lisa can read them back; this returns
zero.

**EHB (extra half-brite)** is what six bitplanes mean when HAM and dual
playfield are both off — it has no enable bit of its own. Index bit 5
then means "the colour in register index[4:0], at half brightness",
which is how a 6-plane screen gets 64 colours from 32 registers, and why
so many Amiga pictures have a dark duplicate of their palette.

**HAM (hold and modify)** is HOMOD with six planes. Index bits 5..4 say
what to do with bits 3..0:

| Code | Effect |
|---|---|
| `00` | set all three components from colour register 0..15 |
| `01` | hold R and G, replace **blue** |
| `10` | hold G and B, replace **red** |
| `11` | hold R and B, replace **green** |

A HAM pixel can change only one component at a time, carrying the other
two from the pixel to its left — 4096 colours on screen at the cost of
horizontal colour resolution.

**The hold register resets per LINE, not per frame.** Carrying it across
a line boundary makes the first pixels of each line inherit the end of
the line above, so the picture smears diagonally — which looks like a
decoding bug in whatever produced the image.

**Extra half-brite is a six-plane mode with a FIVE-bit palette**, and
on AGA that has to be said out loud: index bit 5 means "half
brightness" and is not part of the register number. The AGA build of
this block reaches all 256 registers, so a lookup that kept bit 5
landed 32 registers further up and the half-bright half of every EHB
screen showed whatever was in the next bank. On OCS the table is 32
entries and the mask happens by itself — which is exactly why no test
here could see it: the only build with 256 registers in it is the one
inside [Lisa](denise_lisa.md), and nothing was asking Lisa for an EHB
pixel. Found by building this block as AGA for `rtlbridge/` and
reading the whole table out of it; `tb_denise_lisa.cpp` checks it now
and a mutation puts it back.

**In an emulator the two kinds of mode want two different questions.**
A normal or half-brite pixel is a function of its index, so a host can
read the whole table out of the chip once a line — 64 evaluations
rather than one a pixel, and exact, because half-brite IS a function
of the index. A hold-and-modify pixel is not: it changes one component
of the pixel before it, so the indices have to go through the chip in
order. `rtlbridge/test_colortable.c` measures both: **0.3 ms a frame**
for a table a line, and **7.7 ms a frame** for HAM pixel by pixel.

## The mouse

| Offset | Name |
|---|---|
| `$00A` | JOY0DAT — port 0: 15..8 Y counter, 7..0 X counter |
| `$00C` | JOY1DAT — port 1 |
| `$036` | JOYTEST — load all four counters |

There is no "mouse moved" flag and no interrupt: the whole mouse driver
is a periodic read and a subtraction. The counters wrap, which is
invisible as long as the mouse moved less than 128 counts between reads.

**The low bit tracks the quadrature line, and that is not an accident:**
a digital joystick uses the same pins, with its switches driving the
quadrature lines directly, so software reads bit 1 XOR bit 0 for
left/right and bit 9 XOR bit 8 for forward/back. Any counter that
changes by one on every transition of its primary line has this property
for free; one that counted whole quadrature cycles would break every
joystick game while the picture still looked fine.

## The border

Denise is told where the display window is, and outside it there is no
playfield: the border is **COLOR00**. That is why an Amiga's border is
the background colour rather than black, and why a program that changes
COLOR00 changes the border too.

The shifters keep running there — the data is already in flight — so
this is a gate on the way out of the priority resolver, not a reset.
Sprites have a separate enable because ECS Super Denise can let them
into the border on their own (BRDSPRT); on an 8362 both follow the
window. BRDSPRT shows sprites in the border but they do **not collide**
there: a real A4000 gives no sprite-sprite collision outside the window
with BRDSPRT set (acct `diw.brdsprt.on`, CLXDAT `$8001`), so the
collision detector only sees what is inside the window.

## The colour burst

**BURST\*** is pin 18, and every Denise has it — 58 on Lisa's PLCC-84.
It is the **colour burst**: the reference a composite receiver
phase-locks its subcarrier oscillator to, sent on the back porch of
every line, and without it a composite picture is monochrome. The gate
is open for a window measured **from the start of the line** (a counter,
not a comparison against `hpos`, because the window is relative to the
line and an ECS or AGA part can reprogram HTOTAL) and **shut through
vertical sync**, because the broad pulses carry no burst in either
standard.

`denise_burst.sv` is shared with Lisa, which is where it was written —
the A4000 schematic is what settled that _BURST is the *colour* burst
and not a memory burst, by putting the net in a group with BLANK and
the syncs. Lisa's option straps, which used to live in the same file,
are `denise_opts.sv`: that is a feature of the A4000's **board** and
this chip has no such pins.

`vsync` comes in as a signal rather than off a pin, which is the same
arrangement as `hpos` and `window`: Agnus owns the beam and this chip is
told about it. That is also why **/CSYNC (pin 32) is a recorded gap** —
it is composite sync coming *in*, for a Denise that synchronises its own
internal timing to an external source, and this core has no internal
timing to synchronise.

## What ECS adds, and where

[Super Denise](denise_super.md) is this chip with an `ECS` parameter
set: the identification at `$07C`, ECSENA and BPLCON3's border bits,
KILLEHB and SHRES. With the parameter clear none of it is there, and
the OCS suites check that -- an 8362 that answered the ECS
identification would have software switch on features it does not have.

## Open questions

1. **Mouse direction.** Which way is "right" is set by how the port is
   wired, not by the chip. If a real mouse comes out inverted, it is one
   XOR in `denise_mouse.sv`. Not checked against hardware.
2. **CLXCON's reset value.** `$0FFF` here, matching minimig, which calls
   it "safe": it enables all six planes with a match value of all ones.
   Resetting to zero would *disable* every plane, and a disabled plane is
   ignored rather than required to be zero — so every plane would match
   and collisions would fire on every pixel. The real chip's reset value
   is not documented anywhere found so far.
3. **Sprite horizontal units.** `hpos` is compared against the 9-bit
   HSTART directly. Whether the real chip's comparison is in colour
   clocks with bit 0 selecting the hires half-pixel, and exactly where
   the pipeline delay puts it relative to the playfield, is not
   confirmed — it will matter when Agnus supplies the beam counters.
4. **ECS and AGA bits.** BPLCON0 bits 7..4, BPLCON1 bits 15..8 and
   BPLCON2 bits 15..7 are ECS and AGA additions and are not implemented;
   two lint waivers in `rtl/amigachips.vlt` name them.
