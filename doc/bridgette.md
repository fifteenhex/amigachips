# Bridgette 8242 — the A3000's bus buffer

Status: **core and pads** — 23 checks, 15 mutations, 5 cells / 0 flops.
Verified in simulation only. `rtl/bridgette/bridgette.sv`. **No pin
wrapper**: the pinout is not on this machine.

Pads: `rtl/bridgette/bridgette_pins.sv` — the electrical layer and a
**partial pin table**, 48 of 100 pins from the **A4000** Rev B
schematic, where U250 is drawn in two halves ("chip half" on sheet 6,
"expansion half" on sheet 13). It is *not* on the A3000 Rev 9 — that
schematic has no symbol with the name and its `BRIDGE_DIR` and
`_BRIDGE` nets drive discrete buffers, which is why an A3000 Rev 9 has
the function and not the chip. The names confirm the shape of it:
`XD(0:15)` is the chipset's bus and `PD(0:31)` the processor's. See
[pads.md](pads.md).

The A3000 has a 32-bit CPU and a 16-bit chipset, and something has to
stand between them. Bridgette buffers the data bus in both directions
and — the part that is logic rather than wire — turns the 68030's way of
saying "which bytes of this transfer are real" into the chip bus's way
of saying it.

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

1. **The pinout.** The pad layer is there -- and for this chip it is
   most of the design, two data buses facing opposite ways -- but the
   pin numbering is not. See [pads.md](pads.md).
2. **Whether the CIAs' byte lanes come through here.** CIA-A is wired
   to D7..D0 and CIA-B to D15..D8 on a 16-bit Amiga, which is why one
   lives at odd addresses and the other at even. On an A3000 something
   has to put a CIA byte on the right quarter of a 32-bit bus, and
   whether that is Bridgette, Fat Gary or board wiring is not settled.
3. **Whether Bridgette has anything to do with address multiplexing.**
   "Bus transceiver" is how it is usually described, and the address
   path to the chip bus needs buffering too.
4. **The 8-bit ports.** The clock and the SCSI board are 8 bits wide
   (see [fatgary.md](fatgary.md) for who says so); which quarter of the
   CPU's bus they sit on is the same question as the CIAs'.
5. **Whether there is a Bridgette in the A4000** or the same job is
   done elsewhere.
