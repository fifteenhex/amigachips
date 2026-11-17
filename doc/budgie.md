# Budgie 390537 — the A1200's bus controller

Status: **core and pads** — 79 checks, 42 mutations, 115 cells / 0
flops.
Verified in simulation only. `rtl/budgie/budgie.sv`.

Pads and pinout: `rtl/budgie/budgie_pins.sv` — the electrical layer and
**128 of 128 pins**, from the A1200 Rev 2 schematic, where U20 is drawn
across four sheets — 4 (the main symbol), 5 ("CLOCK PART"), 7 ("POWER")
and 12 ("BUS PART") — found with `tools/sym_find.py`, merged with
`tools/sym_merge.py`, no conflicts. See [pads.md](pads.md).

**The pin table says this chip is more than a decoder**, three times
over, and each time the net names say exactly what:

1. **It splits Alice's strobes.** `_CAS`, `_RAS` and `_DWE` come **in**
   from Alice, and `CAS_LL_`, `CAS_LM_`, `CAS_UM_`, `CAS_UU_`,
   `CAS_XX_`, `RAS_0_`, `RAS_1_`, `BWE_` and `OEB_` go out. The memory
   is Alice's, as it is on every Amiga; Budgie splits her strobes.
   *Implemented.*
2. **It is the 32-to-16 bridge.** `D(0:31)` faces the CPU, `DRD(0:31)`
   the chip RAM — and `XD(0:15)` faces the chipset, with `XEN_` and
   `_BGACK`. So the narrowing an A4000 gives to Bridgette
   ([bridgette.md](bridgette.md)) is Budgie's here. **Not
   implemented** — a recorded gap, and not a blocked one.
3. **It is the clock generator.** `OSC` and `C28MHz` in; `CPUCLK`,
   `CDAC_`, `C7MHz`, `CCK`, `CCK_4`, `XCLK` and `XCLKEN_` out. That is
   the same tree Fat Gary makes on an A3000, pin for pin — see
   [fatgary.md](fatgary.md), where it *is* implemented. **Not
   implemented here.**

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

## Alice's strobes, fanned out

Alice runs the chip RAM — /RAS, /CAS and the write strobe are hers, and
so is refresh, which is why there is no second row counter here. What
Budgie contributes is the split:

* **four /CAS, one per byte lane** of a 32-bit word, chosen by the
  68EC020's `SIZ` and `A1:A0`. `SIZ = 00` means **four** bytes, which
  is the encoding that catches people out, and the first byte of a
  transfer goes on the **high** lanes — so a byte at offset 0 is
  `CAS_UU_`.
* **two /RAS, one per bank**, by one address bit. 2 MB in two banks of
  1 MB puts it at A20; it is a parameter for the same reason
  [Ramsey](ramsey.md)'s is.
* **the data buffers**, which face the CPU while it has the bus and are
  off while Alice has it — she talks to the memory directly.

**Alice's own cycles take all four lanes**, whatever `SIZ` happens to
be: she fetches 32 bits and does not drive the CPU's size pins, so a
controller that applied the CPU's decode to her cycles would fetch a
quarter of every bitplane word. That is the first mutation in the
suite.

And the memory being 32 bits wide is why **Lisa's data bus is**: the
memory, the fetch and the display chip are all that wide, which is
where AGA's bandwidth comes from. See
[denise_lisa.md](denise_lisa.md#what-is-not-implemented).

## The data path

`D(0:31)` to the CPU and `DRD(0:31)` to the chip RAM are separate pins,
so the chip is a **buffer** between them — and a buffer has a
direction. On a read the memory drives and the CPU listens; on a write
the other way round; and **only one side is ever driven**, which is the
whole of the safety requirement. Two drivers on one bus is a short
circuit through two output stages, not a wrong answer.

It turns on for a **chip RAM cycle and nothing else**. A buffer that
turned on for a ROM or Gayle cycle would drive the chip RAM's bus
during an access that has nothing to do with it — and the condition for
"a chip RAM cycle" is the select itself, `chipram_n`, which already
carries the rest: no cycle, another master, or Alice using the bus. A
second test of /DBR here would be the same decision twice, and the
mutation suite says so.

## What is still a gap

**DRA(0)**, the one DRAM address bit Budgie supplies where Alice
supplies the rest. What it does is not guessable from the name.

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
   be; the A4000 Rev B schematic has no symbol with the name, and the
   jobs are split there between Bridgette and the memory controller.
5. **Whether /DBR is the signal's real name on this machine** — it is
   Agnus's name for it — and whether Alice drives it per access or for
   a whole DMA slot.
6. ~~**The pinout.**~~ Read: 128 of 128 pins, above.
7. **What `CAS_XX_` (pin 19) is for.** Four byte lanes are accounted
   for by `CAS_LL_`, `CAS_LM_`, `CAS_UM_` and `CAS_UU_`; a fifth /CAS
   is one more than a 32-bit word needs. The name suggests "don't
   care", which would make it the strobe for an access whose lanes are
   not being decoded — a refresh, or a chipset cycle — but that is a
   reading of a name.
8. **What `DRA(0)` is for.** The one DRAM address bit Budgie supplies
   where Alice supplies the rest. Not guessable from the name, and
   Akiko has `DRA(0)`, `DRA(1)` *and* `BDRA(1)`, which makes it less
   guessable rather than more.
9. **Whether `XSTORED`-style latching applies here too.** Budgie has
   no equivalent pin, so its 32-to-16 path is presumably transparent
   where Bridgette's is latched — worth knowing before implementing
   item 2 above.
