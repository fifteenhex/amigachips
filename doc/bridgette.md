# Bridgette 8242 — the bus buffer

Status: **core, pads and a complete pin table** — 23 checks, 15
mutations, 5 cells / 0 flops. Verified in simulation only.
`rtl/bridgette/bridgette.sv`.

Pads and pinout: `rtl/bridgette/bridgette_pins.sv` — **100 of 100
pins**, from the **A4000** Rev B schematic, where U250 is drawn in two
halves ("chip half" on sheet 6, "expansion half" on sheet 13), read off
with `tools/sym_find.py` and merged with `tools/sym_merge.py`, no
conflicts. It is *not* on the A3000 Rev 9 — that schematic has no
symbol with the name and its `BRIDGE_DIR` and `_BRIDGE` nets drive
discrete buffers, which is why an A3000 Rev 9 has the function and not
the chip. See [pads.md](pads.md).

## What the pinout says, and what it costs this core

**The package has three data buses, not two**, and no data strobes at
all:

| Side | Pins | Control |
|---|---|---|
| processor | `PD(0:31)` | — |
| chip bus | `CD(0:31)` | `CDIR`, `_CLATCH`, `_COEL`, `_COEH`, `_CBR`, `CBR_DIR` |
| expansion | `XD(0:15)` | `XDIR`, `_XOEL`, `_XOEH`, `XSTORED`, `XCLK` |

Three things follow, and the first two contradict what this file said
before the table was read:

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

**RECORDED GAP.** The core below models the A3000's *function* — a
32-bit CPU talking to a 16-bit chipset through synthesised /UDS and
/LDS — which is real work that an A3000 Rev 9 does in discrete logic,
and is a correct model of that. It is **not** a model of the A4000's
8242, whose pins say it is a three-bus latching switch. Replacing it
with one is the outstanding behavioural item for this chip; the
section below is kept because the 68030 byte-lane rule it works out is
needed either way, by whatever generates the chip bus's strobes.

## The two ways of saying it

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

## When the strobes may happen at all

They are what tell a custom chip to look at the bus, so a cycle to fast
RAM must not produce them — two things would answer. Both conditions
are needed: a cycle (/AS) *and* a cycle to the chipset.

## The data path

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
