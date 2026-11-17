# Budgie 390537 — the A1200's bus controller

Status: **core and pads** — 53 checks, 27 mutations, 84 cells / 0 flops.
Verified in simulation only. `rtl/budgie/budgie.sv`.

Pads: `rtl/budgie/budgie_pins.sv` — the electrical layer, and **87 of
the 128 pins** from the A1200 Rev 2 schematic. See [pads.md](pads.md).

**The pin table says this chip is more than this core models.** It has
two 32-bit data buses (`D(0:31)` to the CPU and `DRD(0:31)` to memory),
four `CAS_` strobes, two `RAS_`, `DRA(0)`, `BWE_` and `WE_`: Budgie is
the A1200's **chip RAM controller and data path** as well as its
decoder — Ramsey's job and Bridgette's, in one part, for a machine with
neither. This core is the decode alone, which is a much larger recorded
gap than this doc used to claim.

The A1200 has a 32-bit CPU (a 68EC020), a 16-bit chipset, no Zorro bus,
and [Gayle](../rtl/gayle/gayle.sv) for its IDE and PCMCIA. What is left
for Budgie is the job [Fat Gary](fatgary.md) does on an A3000 — decode
the address, say how wide the thing being addressed is, end the cycle —
plus the one thing Fat Gary does not have to do.

## Holding the CPU off the chip bus

In an A1200 the chip RAM is the only RAM there is, unless somebody has
fitted a trapdoor card. So every CPU access goes through a bus the
chipset is also using, and Alice asserts **/DBR** — data bus request —
while it is using that bus for DMA. For as long as that is true, a CPU
access to anything on the chip bus must **wait**.

That is what makes an A1200 slow down when the display gets wide, and it
is the one behaviour in this chip that software can feel.

**Waiting means the selects are not asserted**, not merely that the
acknowledgement is withheld. Asserting them would put the custom chips'
addresses on a bus somebody else is using.

**And an access to ROM or to a trapdoor card does not wait**, because
those are not on the chip bus. A core that held every cycle off would
make a machine with fast RAM no faster than one without — which is the
kind of fault that gets blamed on the expansion. Both halves of that are
mutations in the suite.

The CIAs count as the chip bus too, which is easy to forget: they hang
off it, not off the CPU's bus.

## The map

Swept page by page, with "exactly one select" checked at every page —
see [tb_fatgary.cpp](../tb/tb_fatgary.cpp) for why a sweep rather than
samples.

| Range | What |
|---|---|
| `$000000`–`$1FFFFF` | chip RAM (2 MB) |
| `$200000`–`$5FFFFF` | nothing — **no Zorro bus on an A1200** |
| `$600000`–`$9FFFFF` | PCMCIA memory space |
| `$A00000`–`$A7FFFF` | PCMCIA I/O space |
| `$BF0000`–`$BFFFFF` | the CIAs, by A12 and A13 |
| `$C00000`–`$D7FFFF` | nothing — **no slow RAM either** |
| `$D80000` | the clock port |
| `$DA0000` | Gayle: IDE and the card |
| `$DE1000` | Gayle's ID register |
| `$DF0000` | the custom chips |
| `$F00000`–`$F7FFFF` | the extended ROM window |
| `$F80000`–`$FFFFFF` | Kickstart |
| `$08000000`–`$0FFFFFFF` | a trapdoor card's fast RAM |

The holes are real and are what distinguishes this machine from an
A2000: an A1200 has no Zorro bus and no slow RAM, so `$200000` and
`$C00000` answer nothing at all.

## Port sizes

| Region | Width | Why |
|---|---|---|
| chip RAM, custom chips | 16 | Alice's bus is |
| Gayle's IDE window | 16 | ATA is |
| PCMCIA memory space | 16 | |
| PCMCIA I/O space | 8 | it is there for 8-bit parts |
| the CIAs, the clock port, Gayle's ID | 8 | |
| ROM and the extended ROM window | **32** | which is why an A1200's ROM is faster than an A600's |
| a trapdoor card | nothing | it answers for itself |

See [fatgary.md](fatgary.md) for the /DSACK encoding and for why getting
a width wrong does not fail cleanly.

## No clock

There is no state in this chip: every output is a function of the
address, the strobes and /DBR. A clock input "because the others have
one" would be an input with nothing to do and a reset with nothing to
reset. If a bus timeout turns out to belong here — open question below —
that is the right time to add one.

## What is not implemented

**A bus timeout.** Whether the A1200 has one, and whether it is here, is
not recorded anywhere found so far. An A1200 reading an empty address
either hangs or gets /BERR from something, and which is a question about
the machine rather than about this chip.

**The clock port's timing.** The A1200's clock port is an 8-bit
peripheral connector with its own timing requirements; this decodes the
window and nothing more.

## Open questions

1. **Where the trapdoor card's RAM sits.** `$08000000` is the usual
   figure for an A1200 accelerator; it is a parameter.
2. **Where the clock port is.** `$D80000` here; `$DC0000` is also
   quoted, and that is the RTC's address on machines that have one — an
   A1200 does not, which may be exactly why the clock port is there
   instead.
3. **The ROM's width.** 32 bits here, which is the usual claim and the
   reason an A1200's ROM is faster than an A600's; a parameter.
4. **Whether Budgie is in the A4000 as well.** It is sometimes said to
   be. Nothing here reflects that.
5. **Whether /DBR is the signal's real name on this machine** — it is
   Agnus's name for it — and whether Alice drives it per access or for
   a whole DMA slot.
6. **The pinout.** The pad layer is there and the pin numbering is
   not; see [pads.md](pads.md).
