# Budgie 390537 — the A1200's bus controller

Status: **core and pads** — 95 checks, 58 mutations, 219 cells / 0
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
   the chip RAM — and `XD(0:15)` faces the chipset, with `XEN_`,
   `UDS_`, `LDS_`, `DS_`, `SIZE_0/1`, `A(0)`, `A(1)` and `R_W`. So the
   narrowing an A4000 gives to Bridgette
   ([bridgette.md](bridgette.md)) is Budgie's here, strobes and all.
   **Implemented**: `rtl/budgie/budgie_xbus.sv`, 26 checks, 19
   mutations, 10 cells / 0 flops.
3. **It is the clock generator.** `OSC` and `C28MHz` in and out;
   `CPUCLK`, `CDAC_`, `C7MHz`, `CCK`, `CCK_4` out; `XCLK` and
   `XCLKEN_` in. That is the same tree Fat Gary makes on an A3000 —
   see [fatgary.md](fatgary.md) — one division further down, because
   Budgie is given the 28 MHz crystal where Fat Gary is given 14.
   **Implemented**: `rtl/budgie/budgie_clocks.sv`, 14 checks, 14
   mutations, 11 cells / 4 flops.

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

| Region                               | Width   | Why                                                  |
| ------------------------------------ | ------- | ---------------------------------------------------- |
| chip RAM                             | **32**  | to the CPU: this chip's buffer is 32 bits (below)    |
| custom chips                         | 16      | Alice's bus is                                       |
| Gayle's IDE window                   | 16      | ATA is                                               |
| PCMCIA memory space                  | 16      |                                                      |
| PCMCIA I/O space                     | 8       | it is there for 8-bit parts                          |
| the CIAs, the clock port, Gayle's ID | 8       |                                                      |
| ROM and the extended ROM window      | **32**  | which is why an A1200's ROM is faster than an A600's |
| a trapdoor card                      | nothing | it answers for itself                                |

### The CPU's port into chip RAM

**Chip RAM answered 16 bits until 22 Dec 2026**, on the reasoning that
Alice's bus is sixteen bits. That is true of HER cycles and is what
DRA(0) is for (below); it is not the width the CPU sees, and the chip's
own data path says so: `cpu_dout = ram_din`, D(0:31) joined to
DRD(0:31) straight through, while the memory holds the odd word of a
long on DRD(15:0). A 68020 told "16 bits" takes every word, the odd one
included, from D(31:16) -- so a CPU read of the odd word through this
buffer would have returned the even one. Thirty-two is the only width
consistent with the buffer. Found by arithmetic while smol68k's A1200
board (`rtl/a1200/a12_mobo.sv`, branch `intern-a1200-20261222`) cut
its CPU's accesses to Budgie's /DSACK; that board's chip RAM path does
not go through this buffer, so the machine ran either way and could not
have shown it. Mutation "chip RAM answered as 16 bits" in
`mutants-budgie.sh`. **Unverified against hardware** like the rest of
this file, but no longer inconsistent with itself.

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

## DRA(0): which HALF of the word Alice is talking to

This was the last gap on the chip and it closed by counting pins rather
than by finding a document. The A1200 Rev 2 schematic says all of it:

* **Alice's chip RAM data bus is sixteen bits.** DRD15..DRD0 are pins
  83, 84 and 1..14 of her 84-pin package and there are no DRD16..DRD31
  on it.
* **Budgie's is thirty-two** — DRD(31:0), pins 37..71 — with four /CAS
  byte lanes and two /RAS banks, and the array is four 512Kx8 DRAMs:
  2 MB, 32 bits wide.
* **Alice supplies ten address bits**, DRA0-DRA9. A 32-bit array of
  that size needs ten rows and nine columns — **nineteen** of her
  twenty word-address bits. The twentieth, the lowest, is not an
  address to that array at all.
* **And Budgie has exactly one DRA pin**: DRA(0), pin 29.

So every access of Alice's is **sixteen bits to a thirty-two bit
memory**, and DRA(0) is which half. Two things follow, and the second is
the one that matters:

**The lanes.** An Alice cycle strobes **two** of the four byte lanes,
not all four — the upper half of the long word (which big-endian puts at
the lower address, so DRA(0) clear) is CAS_UU and CAS_UM, and the lower
half is CAS_LM and CAS_LL. On a read all four would be harmless; on a
**write** all four would put her word in the half she addressed *and* in
the one beside it, so every blit, every disk sector and every copper
MOVE into chip RAM would destroy the neighbouring word. That is what
this core did before DRA(0) was understood.

**The halves.** Which half *Alice's own pins* are on is a separate
question from which half she is addressing, and the schematic answers it
the same way it answered Fat Gary's one data pin: with the **bus index
column**. Her DRD15..DRD0 (pins 83, 84 and 1..14) tap the DRD(31:0) bus
at indices **31 down to 16**, so Alice is wired to the **high** half —
which is where big-endian puts the even word.

That had to be read off a *rendering* (`tools/pdf_crop.py`) rather than
the text layer, because the text layer gives a symbol's own pin names
and not the nets they land on; reading "DRD15..DRD0" as the low half is
exactly the mistake this core made first.

So her cycle to the **even** word needs nothing from Budgie: she and
the memory are already connected. Her cycle to the **odd** word needs
Budgie to join the two halves of its own DRD bus, in the direction the
cycle has: DRD(15:0) → DRD(31:16) for a read, DRD(31:16) → DRD(15:0)
for a write. The direction comes from Alice's own write strobe, because
she drives no R/W to this chip. Hence one output enable per half.

It also settles what an AGA wide fetch *is* on this machine: with a
16-bit Alice bus, a 32- or 64-bit FMODE fetch can only be several
16-bit accesses inside one slot — which is exactly how `agnus_bpldma.sv`
and `agnus_sprdma.sv` fetch, holding the slot until the last word. See
[agnus_alice.md](agnus_alice.md).

## The question the halves raise

Lisa's own data bus is **thirty-two bits** and it is on this same
DRD(31:0) (A1200 Rev 2, U4), so a wide AGA bitplane fetch wants all
four byte lanes strobed at once — and an Alice cycle here strobes
**two**, because that is what her sixteen data pins can carry. The two
statements can both be true only if a wide fetch is **several 16-bit
accesses in one slot**, which is how this project's Agnus fetches and
what the 16-bit Alice bus forces anyway.

What is NOT settled is whether the real bridge can tell a
bitplane-destined cycle from one of Alice's own — nothing on its pins
says which, and it has no RGA bus to look at. If it can, it could
strobe four lanes for the one and two for the other. This core does not
try: two lanes, always, which is the safe half of the uncertainty,
because the alternative corrupts memory on every write.

## What is still a gap

Nothing on the decode. `CAS_XX_`'s *meaning* is still a reading rather
than a fact — see the open questions — and the clock tree is this
chip's as well (`budgie_clocks.sv`).

**`CAS_XX_` is not in this list**, though its *meaning* is unverified:
the pin is driven, as Alice's /CAS with no lane gating, because
leaving a /CAS on a DRAM array floating is worse than driving it on a
reading that might be wrong. See the open questions.

## The chipset's side: /UDS and /LDS from SIZE and A0

`rtl/budgie/budgie_xbus.sv`. The rule is a page of 68030
dynamic-bus-sizing reasoning and it is worked out once, in
[bridgette.md](bridgette.md#the-two-ways-of-saying-it) — the A3000 does
the same job in discrete logic and this project models that too, so
there is one derivation and two implementations. The four lines are
written out in both rather than shared, because the two are different
silicon that happen to contain the same rule; each has its own
mutation suite, so each is verified.

What is Budgie's own and Bridgette has no equivalent of is **/DBR**:
the strobes, the buffer enable and the data drivers are all suppressed
while Alice is using the chip bus, because the chipset is already being
driven by somebody else. A core that asserted /UDS there would have two
things talking to Denise at once.

## The clock tree

`rtl/budgie/budgie_clocks.sv`. Three divider stages where Fat Gary has
two, because `OSC` and `C28MHz` are both on this package: 28 → 14
(CPUCLK) → 7 (C7MHz) → 3.5 (CCK). A two-bit divider here would make a
14 MHz C7MHz and a chipset running at twice its design rate, which is
why the testbench counts the rates **against the oscillator** rather
than against each other — every ratio is right in that mistake and
every rate is wrong.

Having the 28 MHz source also means `CDAC_` can be a true quarter-period
shift of C7MHz, where Fat Gary, given 14 MHz, can only invert 7M. See
the open questions: whether the real part does the quarter shift is an
assumption, and the argument for it is that `CDAC_` and `C7MHz` are
separate pins, which a half-period shift would make redundant.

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
7. **What `CAS_XX_` (pin 19) denotes.** Four byte lanes are accounted
   for by `CAS_LL_`, `CAS_LM_`, `CAS_UM_` and `CAS_UU_`; a fifth /CAS
   is one more than a 32-bit word needs. The others are byte
   *positions* — lower and upper — and XX is not a position, so it
   reads as the don't-care: the strobe for an access whose lanes are
   not being decoded, which is a refresh. **Implemented that way**, as
   Alice's /CAS with no lane gating, because the alternative is leaving
   a /CAS pin on a DRAM array undriven and a floating strobe is worse
   than a wrong one. The *reading* is unverified; the pin is driven.
8. ~~**What `DRA(0)` is for.**~~ **Answered, and implemented:** it is
   Alice's lowest word-address bit, and it says which half of the
   32-bit chip RAM word her 16-bit cycle is to. The argument is a pin
   count and is above; the same dropped bit as Akiko's, reached from
   Budgie's own pins rather than by transferring Akiko's reading.
9. ~~**Whether `XSTORED`-style latching applies here too.**~~ Budgie
   has no equivalent pin, so its 32-to-16 path is transparent where
   Bridgette's is latched, and `budgie_xbus.sv` is written that way.
10. **Whether `CDAC_` is a quarter-period shift of C7MHz or a half.**
    A half makes it the same waveform as `C7MHz`, which would make one
    of the two pins pointless; a quarter is what the core does and is
    an assumption. One scope probe on a real A1200 settles it, and
    this project has neither the board nor the scope.
11. **Whether `CCK_4` is CCK a quarter of a period out of phase** —
    Fat Gary's `CCKQ`, which is the signal the chipset needs — **or CCK
    divided by four**, 887 kHz, which nothing in the machine has an
    obvious use for. The first is implemented. Same remark about the
    scope.
12. **Whether `XCLK` and `XCLKEN_` are inputs**, as Fat Gary's are.
    The symbol does not draw directions and the names match Fat Gary's
    exactly, which is the argument; it is still an argument from a
    name.
