# 8373 Super Denise — the ECS display chip

Status: **done** — core, pads and the pin numbering — 45 checks, 32 mutations, 4090 cells / 1177 flops (an
8362 is 3866 / 1156, so ECS costs 224 cells and 21 flops). Verified in
simulation only. `rtl/denise8362/denise_super.sv` is the tie-off; the
behaviour lives in `denise8362.sv` and `denise_priority.sv` behind an
`ECS` parameter, and the rest is [Denise](denise8362.md).

Pads: `rtl/denise8362/denise_super_pins.sv` — the electrical layer **and
the pin numbering**: the 8373 is pin-compatible with the 8362, whose
table is in Appendix J, and pin 34 is the one difference. See
[pads.md](pads.md).

**Pin-compatible with an 8362** in both its packages, which is why it is
a drop-in upgrade on an A500 — and why everything it adds had to fit
into registers that already existed and bits that were spare.

| Addition | Register |
|---|---|
| **the identification** | `$07C` DENISEID, reads `$FFFC` |
| **ECSENA** | BPLCON0 bit 0 — gates the BPLCON3 additions |
| **BRDRBLNK** | BPLCON3 bit 5 — the border is blanked, not filled |
| **BRDSPRT** | BPLCON3 bit 1 — sprites visible in the border |
| **KILLEHB** | BPLCON2 bit 9 — the off switch EHB never had |
| **SHRES** | BPLCON0 bit 6 — super-hires, 35 ns pixels |
| **BRDNTRAN** | BPLCON3 bit 4 — the border is not "background" to /ZD |
| **ZDCLKEN** | BPLCON3 bit 2 — /ZD carries a pixel clock |
| **EXTBLKEN** | BPLCON3 bit 0 — /ZD carries the blanking, and an external source may blank |

## The border, which OCS Denise has too

Adding Super Denise meant giving Denise a **display window input** it
did not have before, and that fixed an OCS gap at the same time:
outside the display window there is no playfield, and the border is
**COLOR00**. That is why an Amiga's border is the background colour
rather than black, and why a program that changes COLOR00 changes the
border with it.

The shifters keep running in the border — the data is already in flight
— so this is a gate on the way out of the priority resolver and not a
reset. Sprites have their own enable, because BRDSPRT lets them into the
border while the playfield stays out.

**BRDRBLNK** blanks the border instead: black, not COLOR00, which is
what a Workbench screen on an A600 looks like and what genlock needs.
The colour table still produces colour 0 underneath; the blank is a
separate output, because on the real chip it is a signal rather than a
colour. Turning it into black is the pad layer's job.

**BRDSPRT** is what lets a mouse pointer leave the screen. Note that it
enables the sprites *only* — a core that let the playfield into the
border with them would show a band of picture outside the window.

## ECSENA, and what it does not gate

BPLCON0 bit 0 gates **BPLCON3's** additions: BRDRBLNK, BRDNTRAN,
ZDCLKEN, BRDSPRT, EXTBLKEN. That is the whole compatibility story — an
ECS machine running OCS software must behave like an OCS machine, and
OCS software leaves that bit clear.

It does **not** gate:

* **the identification**, because software has to be able to read it
  before it knows whether to set the bit;
* **KILLEHB**, which lives in BPLCON2. OCS software writes BPLCON2 too,
  but it writes zero to bit 9, so there is nothing to protect it from;
* **SHRES**, which is a bitplane mode in BPLCON0 rather than one of
  BPLCON3's additions.

Each of those is a mutation in the suite, in both directions: a core
that gates too much and one that gates too little are both wrong and
fail differently.

## KILLEHB

Before this chip, six bitplanes **always** meant extra-half-brite
unless HAM or dual playfield was on, because EHB has no enable bit of
its own. KILLEHB is the off switch, and with it a 6-plane screen is 32
ordinary colours with the sixth plane free for something else — a mask,
a priority plane, whatever the program wants.

**It must not touch HAM.** They are both "six planes plus something",
and a core that reads KILLEHB as "no special six-plane mode" turns a
HAM picture into 32 flat colours, which looks like a decoding bug in
whatever produced the picture. The testbench checks a HAM pixel with
KILLEHB set, using **index 31** rather than index 15: a HAM code of 00
picks a colour register, which is what the plain indexed path does too,
so index 15 gives the same answer either way and cannot tell HAM from
no HAM.

## SHRES

BPLCON0 bit 6: super-hires, 35 ns pixels — four per colour clock
instead of two. This core **reports** it rather than generating it,
because the pixel rate is the clock generator's business. What Denise
contributes is the shifter rate, and the shifters here are driven by
`pix_en` from outside for exactly that reason, so a super-hires design
drives `pix_en` four times per colour clock and the same shifters do the
work.

The matching Agnus side — the bandwidth to feed it — is the ECS Agnus's
programmable beam, see [agnus_ecs.md](agnus_ecs.md).

## /ZD, and the three genlock bits

`/ZD` is the **zero detect** pin: Super Denise asserts it on a pixel
whose colour index is **zero**, which is what a genlock needs in order
to key an external picture through the Amiga's background. That is the
pin's default job, and the one an 8373 does with every genlock bit
clear.

The three BPLCON3 bits change what it carries:

| | /ZD carries |
|---|---|
| nothing set | zero detect: asserted where the index is 0 |
| **ZDCLKEN** | a **pixel clock** — the pin becomes a clock output |
| **EXTBLKEN** | the **blanking**, which the registers program |

ZDCLKEN wins over EXTBLKEN here, which is a guess and labelled as one
below. All three are gated by ECSENA like the rest of BPLCON3, so an
8373 in an OCS machine running OCS software holds the pin at its zero
detect behaviour.

**BRDNTRAN** is the odd one, and the name is the clue: *border not
transparent*. The border is colour 0, so a naive zero detect asserts
`/ZD` across the whole border and the external picture appears
everywhere outside the display window. With BRDNTRAN set the border
stops counting as background and the keying is confined to the window —
which is what you want when the Amiga's border is meant to be part of
the Amiga's picture rather than a hole in it.

So the pin is:

```
    zd_zero = inside the window ? (index == 0) : ~brdntran
```

and the testbench checks all four combinations of window and BRDNTRAN,
because a core that got the border's sense backwards would still pass
every check taken inside the display window.

**EXTBLKEN also works the other way.** It is the bit that lets an
external source blank the display, which is the other half of genlock:
the Amiga has to be able to get out of the way of the picture it is
keying. So there is an `ext_blank` input, and it only reaches the blank
output with EXTBLKEN set — a core that honoured it unconditionally
would have a genlock card blank an ordinary display.

### What the video slot confirms

`/ZD` goes to the **Amiga video slot**, and the *A4000/A3000 Hardware
Developer Notes* §14.2.3 names the pin it lands on:

> **Pixel Switch (/PIXELSW).** Background color indicator (color 0) on a
> pixel by pixel basis. 47 ohm terminated, /PIXELSW. Pin 30.

That is the zero-detect reading, from a document: a per-pixel indicator
that this pixel is colour 0. A genlock card keys its own picture through
exactly those pixels, which is why the signal exists and why BRDNTRAN —
"border not transparent" — has to be able to take the border out of it.

It also settles the drive type, which this project had as an open
question: **47 Ω terminated** is a driven line, not an open-collector
one, so the pad layer's push-pull output is right.

The same section is worth knowing for the rest of the display chain:
the analogue RGB outputs are 0.7 V p-p into 47 Ω, the digital RGBI
output is "made up of the most significant bits of the 12 or 24 bit
video" with intensity taken from "the middle bit of the Blue bits", and
**BLANK** is brought out as its own pin on "A4000 and AA machines
only" — which is what this core's `blank` output is for.

### What is still a guess here

The semantics above are **inferred**, and this is the one place in the
Denise chain where that is true of a whole feature rather than a detail.
minimig declares all three bits and acts on none of them, with a comment
that reads `zd pin ??`; the Hardware Reference Manual's ECS appendix
names the bits and says what they are for without saying what the pin
then does. What is implemented is the reading that makes the names and
the purpose consistent:

* a zero-detect pin is for keying, so BRDNTRAN must affect the keying;
* a clock on the same pin cannot coexist with a level on it, so ZDCLKEN
  has to replace rather than modify;
* EXTBLKEN names an *enable* for something external, so it gates an
  input as well as selecting an output.

A board with a real 8373 and a genlock card would settle it in an
afternoon. Until then the mutations pin the implementation to itself
and the doc says which parts are load-bearing.

## The identification

`$07C` reads `$FFFC` on Super Denise and `$00F8` on Lisa. There is **no
such register** on an 8362: a read gets whatever the bus is holding,
which on a real machine is `$FFFF`. This core answers zero there and
leaves the floating value to the pad layer, which is the only place that
can honestly produce one — a core that answered `$FFFF` from the logic
would be lying about where the value comes from, and it is not even the
same lie on every machine.

## What is not implemented

Recorded here rather than left to be discovered. Named lint waivers in
`rtl/amigachips.vlt` cover them.

**The ECS scan modes themselves.** Productivity (640×480 non-interlaced)
and super-hires are a bandwidth and pixel-clock arrangement between
Agnus, Denise and the monitor; Denise's contribution is SHRES and the
shifter rate, which are here. Nothing in this core sets a pixel clock,
by design — see the two deliverables in [the roadmap](roadmap.md).

**ZDCTL/ZDBPSEL**, the same genlock story one register along: they
select a *bitplane* as the keying source instead of the colour index,
which is a different path through the priority resolver rather than a
different decision at the end of it. The use is a dedicated overlay
plane — one bitplane decides where the external picture shows through,
independently of what colour the other planes happen to make, so the
keying survives a palette change.

**THE BIT POSITIONS ARE NOT KNOWN, and this file used to say "BPLCON2
bits 8..7" with no source.** That claim is wrong on at least one count:
the reference core has `rdram = bplcon2[8] & aga` — bit 8 is the
colour-table read-back enable — and implements no ZD keying bits at
all, so it is no help for the rest either. The *Hardware Reference
Manual* does not describe them, and the only bits of BPLCON2 this
project can cite are 6..0 (priority) and 9 (KILLEHB).

So this is a gap **blocked on a register layout nobody here can cite**,
not work waiting to be done. It was listed as the latter for a while,
and the difference matters: guessing two bit positions would put a
keying signal on the pin for whatever *other* feature those bits really
select, which is worse than leaving the feature out. The behaviour
itself is four lines once the positions are known — a mux on the /ZD
pin, selecting `planes[n]` instead of the zero detect.

## Open questions

1. **Whether BRDRBLNK blanks the border only, or the whole
   non-display area including the horizontal blank.** This
   implementation blanks wherever the display window is not active,
   which is what minimig does.
2. **What a read of `$07C` really returns on an 8362.** `$FFFF` is the
   usual answer and is a floating bus rather than a register, so it
   depends on the machine and on what was last on the bus.
3. **Which genlock bit wins** when ZDCLKEN and EXTBLKEN are both set.
   ZDCLKEN does here; nothing found says so.
4. **Whether ZDCLKEN's clock is the pixel clock or something derived
   from it.** The pin's other two jobs are levels; this one is a clock,
   and what a genlock wants to be clocked by is not stated. (The drive
   type is no longer a question: /PIXELSW is 47 Ω terminated and so
   driven — see above.)
5. **SHRES's interaction with BPLCON1's scroll.** A 35 ns pixel needs
   a finer scroll than BPLCON1's four bits per playfield can express;
   AGA solved it with more bits, and what ECS does is not recorded
   anywhere found so far.
