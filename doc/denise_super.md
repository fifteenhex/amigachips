# 8373 Super Denise — the ECS display chip

Status: **done** — 31 checks, 21 mutations, 3914 cells / 1159 flops (an
8362 is 3866 / 1156, so ECS costs 48 cells and 3 flops). Verified in
simulation only. `rtl/denise8362/denise_super.sv` is the tie-off; the
behaviour lives in `denise8362.sv` and `denise_priority.sv` behind an
`ECS` parameter, and the rest is [Denise](denise8362.md).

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
separate output, because on the real chip it is the `/ZD` pin's business
and not a colour. Turning it into black is the pad layer's job.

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

**BRDNTRAN** (BPLCON3 bit 4), **ZDCLKEN** (bit 2) and **EXTBLKEN**
(bit 0) are the genlock controls: they decide what the `/ZD` pin does
and when an external source may blank the display. The register stores
them and reads them back and nothing acts on them, because what they
control is a pin rather than a pixel.

**The ECS scan modes themselves.** Productivity (640×480 non-interlaced)
and super-hires are a bandwidth and pixel-clock arrangement between
Agnus, Denise and the monitor; Denise's contribution is SHRES and the
shifter rate, which are here. Nothing in this core sets a pixel clock,
by design — see the two deliverables in [the roadmap](roadmap.md).

**ZDCTL/ZDBPSEL** (BPLCON2 bits 8..7), the same genlock story one
register along.

## Open questions

1. **Whether BRDRBLNK blanks the border only, or the whole
   non-display area including the horizontal blank.** This
   implementation blanks wherever the display window is not active,
   which is what minimig does.
2. **What a read of `$07C` really returns on an 8362.** `$FFFF` is the
   usual answer and is a floating bus rather than a register, so it
   depends on the machine and on what was last on the bus.
3. **SHRES's interaction with BPLCON1's scroll.** A 35 ns pixel needs
   a finer scroll than BPLCON1's four bits per playfield can express;
   AGA solved it with more bits, and what ECS does is not recorded
   anywhere found so far.
