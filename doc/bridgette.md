# Bridgette 8242 — the bus buffer

Status: **two cores, both with pads, and a complete pin table.**

| Core | What it is | Checks | Mutations |
|---|---|---|---|
| `rtl/bridgette/bridgette_8242.sv` | **the part**: a three-bus latching switch, as the 100-pin table describes it | 38 | 25 |
| `rtl/bridgette/bridgette.sv` | **the function**: the A3000's 32-bit CPU reaching a 16-bit chipset, /UDS and /LDS synthesised from SIZ and A0 | 23 | 15 |

302 cells / 49 flops for the part, 5 / 0 for the function. Verified in
simulation only. Pads: `bridgette_8242_pins.sv`, which carries the pin
table, and `bridgette_pins.sv`.

Pinout: **100 of 100 pins**, from the **A4000** Rev B schematic, where
U250 is drawn in two halves ("chip half" on sheet 6, "Expansion half of
BRIDGETTE" on sheet 13), located with `tools/sym_find.py` and merged
with `tools/sym_merge.py`, no conflicts. It is *not* on the A3000 Rev 9
— that schematic has no symbol with the name and its `BRIDGE_DIR` and
`_BRIDGE` nets drive discrete buffers, which is why an A3000 Rev 9 has
the function and not the chip. See [pads.md](pads.md).

**Why two cores.** The function is real and an A3000 does it; the part
is a different thing, and the pin table is what showed that. Keeping
both is the same pattern as `gayle`/`gayle_a600` and
`agnus_fat`/`agnus_alice`: one chip's name over two things that are
genuinely different, each with its own testbench and mutation suite.

## What the pinout says

**The package has three data buses, not two**, and no data strobes at
all:

| Side | Pins | Control |
|---|---|---|
| processor | `PD(0:31)` | — |
| chip bus | `CD(0:31)` | `CDIR`, `_CLATCH`, `_COEL`, `_COEH`, `_CBR`, `CBR_DIR` |
| expansion | `XD(0:15)` | `XDIR`, `_XOEL`, `_XOEH`, `XSTORED`, `XCLK` |

Three things follow, and the first two contradict what this file said
before the table was read — which is why there are now two cores and
not one:

1. **The 16-bit side is Zorro, not the chipset.** On an A4000 the chip
   bus is 32 bits wide like everything else — that is where AGA's
   bandwidth comes from (see [budgie.md](budgie.md) and
   [denise_lisa.md](denise_lisa.md)) — so `CD(0:31)` faces the chipset
   at full width and the narrowing is for the expansion bus.
2. **There is no `/UDS` or `/LDS` on the package.** What there is
   instead is a *pair of output enables per side*, `_COEL`/`_COEH` and
   `_XOEL`/`_XOEH`: the halves of a 32-bit word, enabled separately.
   That is how a longword reaches a 16-bit bus — one half at a time —
   and `XSTORED` plus `XCLK` say the other half is held in a latch
   rather than re-fetched.
3. So this is a **latching** bus switch, not a transparent buffer:
   `_CLATCH` on the chip side and `XCLK` on the expansion side are
   clocks, and a core with no flip-flops cannot be it.

## The part: a three-bus latching switch

`rtl/bridgette/bridgette_8242.sv`. **The absence on the package is the
design.** A chip with no address pin, no SIZ, no R/W and no /AS cannot
decide anything — there is nothing on its pins to decide *from*. So
every control pin is an input, the chip is a pure slave, and its whole
behaviour is a switch matrix of **four 16-bit paths**:

| Path | From | To | Enable | Direction |
|---|---|---|---|---|
| C low | `PD(15:0)` | `CD(15:0)` | `_COEL` | `CDIR` |
| C high | `PD(31:16)` | `CD(31:16)` | `_COEH` | `CDIR` |
| X low | `PD(15:0)` | `XD(15:0)` | `_XOEL` | `XDIR` |
| X high | `PD(31:16)` | `XD(15:0)` | `_XOEH` | `XDIR` |

Two enables on a side, and a 16-bit bus has no two halves to enable —
so they are not "this side's halves", they are **which half of the
32-bit word this side talks to**. That is what makes a longword cross
the expansion bus in two transfers, and what lets a 16-bit card write
into one half of 32-bit chip RAM and leave the other alone.

`_CBR` with `CBR_DIR` takes the processor out of it: while it is
asserted the transfer is between the chip bus and the expansion bus, in
the direction `CBR_DIR` gives, and `PD` is not driven at all. A core
that drove it there would put this chip's output stage against the
CPU's during somebody else's DMA.

`_CLATCH` and `XCLK` are the two clocks, and the chip has no other —
which is why the core captures on an edge the board supplies rather
than on a local clock. The latches are what the testbench tests
hardest: **a transparent path passes every routing check** and fails
only when the source changes under the hold, so that is the case the
mutation suite makes sure can fail.

What is inferred, and how strongly, is listed at the top of the core.
The two weakest are what `_CBR`/`CBR_DIR` mean and which direction
`XSTORED` points, both of which are open questions below. The
strongest — that every control pin is an input — is not really an
inference at all: it is what is left once you notice what the chip
cannot possibly do.

## The function: /UDS and /LDS from SIZ and A0

`rtl/bridgette/bridgette.sv`, and the rest of this file. The byte-lane
rule it works out is needed either way, by whatever generates the chip
bus's strobes.

### The two ways of saying it

| | |
|---|---|
| **a 68000** | /UDS and /LDS: two strobes, one per byte of its 16-bit bus. Every Amiga custom chip was designed around them. |
| **a 68030** | SIZ1, SIZ0 and A0: a transfer *size* and an address, from which the active byte lanes follow. No data strobes at all. |

So the chip bus's strobes have to be **made**, and the rule comes out of
the *MC68030 User's Manual*'s dynamic bus sizing: a 16-bit port is wired
to the CPU's D31..D16, the operand is aligned to the most significant
end of the transfer, and for such a port

* **/UDS** is active when A0 is 0;
* **/LDS** is active when A0 is 1, **or** when the transfer is longer
  than a byte.

All eight cases, which the testbench enumerates rather than samples:

| Size | Address | Strobes |
|---|---|---|
| byte | even | /UDS |
| byte | odd | /LDS |
| word | even | both |
| word | **odd** | /LDS, and the CPU comes back for the rest |
| long | even | both |
| long | odd | /LDS |
| 3 bytes | even | both |
| 3 bytes | odd | /LDS |

**The misaligned word is the case worth staring at.** It is legal on a
68030 and becomes two bus cycles. Get its strobes wrong and the machine
works until some program does an unaligned access — which in practice
means it works until somebody runs a C compiler's output.

**SIZ = 00 is a LONG WORD, not "nothing".** A core that reads zero as
the small case gets three sizes out of four right.

### When the strobes may happen at all

They are what tell a custom chip to look at the bus, so a cycle to fast
RAM must not produce them — two things would answer. Both conditions
are needed: a cycle (/AS) *and* a cycle to the chipset.

### The data path

A straight through-connection of the **upper half word**, because that
is where a 16-bit port lives on this CPU: the chip bus's D15..D0 are the
CPU's D31..D16. No shifting and no byte swapping.

A core that mirrored the read data onto both halves of the CPU bus would
**work for reads and corrupt writes**, which is the kind of asymmetry
that takes a long time to find.

A byte at an odd address is on D23..D16, which is the low byte of the
port — the same wires, which is why no steering is needed for it either.

## Open questions

1. ~~**The pinout.**~~ Read: 100 of 100 pins, above.
2. **What the latches are for, exactly.** `_CLATCH`, `XCLK` and
   `XSTORED` are on the package and their *purpose* is inferable
   (holding one half of a longword while the other crosses a 16-bit
   bus) but their *timing* is not: which edge, and whether `XSTORED`
   is an output saying "the latch is full" or an input saying "use
   it". Nothing on hand says, and a replacement part gets this wrong
   in a way that only shows up on a Zorro II card doing longword
   transfers.
3. **Which way `_CBR`/`CBR_DIR` point.** The name reads as "chip bus
   request" — Alice asking for the chip bus — which would make `_CBR`
   an input and `CBR_DIR` the direction Bridgette should take while
   she has it. That is a guess from the name, which is the weakest
   kind of evidence this project admits.
4. **Whether the CIAs' byte lanes come through here.** CIA-A is wired
   to D7..D0 and CIA-B to D15..D8 on a 16-bit Amiga, which is why one
   lives at odd addresses and the other at even. On an A3000 something
   has to put a CIA byte on the right quarter of a 32-bit bus, and
   whether that is Bridgette, Fat Gary or board wiring is not settled.
5. **Whether Bridgette has anything to do with address multiplexing.**
   "Bus transceiver" is how it is usually described, and the address
   path to the chip bus needs buffering too.
6. **The 8-bit ports.** The clock and the SCSI board are 8 bits wide
   (see [fatgary.md](fatgary.md) for who says so); which quarter of the
   CPU's bus they sit on is the same question as the CIAs'.
7. ~~**Whether there is a Bridgette in the A4000**~~ — there is, and
   that is the only board here that has one.
