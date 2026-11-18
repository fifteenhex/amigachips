# Gayle 391010 — Gary's job, plus IDE and PCMCIA

Status: **done** — core, pads and the pin numbering — 74 checks (61 +
13) and 28 mutations (23 + 5) across the A1200 and A600 builds, 91
cells /
8 flops. Verified in simulation only. `rtl/gayle/gayle.sv`.

Pads: `rtl/gayle/gayle_pins.sv` — the electrical layer **and the pin
numbering**: 78 of 84 pins, merged from three fragments of the symbol
in the A1200 Rev 2 schematic (the six missing are not on those
fragments and are most likely supplies). See [pads.md](pads.md).

Two things the table settles: Gayle answers with **/DSACK0 and
/DSACK1**, not /DTACK — the A1200's 68EC020 takes a port size, where
this core emits `dtack_pull` — and the PCMCIA slot is most of the chip,
with the card-detect pair, the write-protect, the battery-voltage pair
and the busy line all pins this core does not have.

Gayle replaces Gary in the A600 and A1200 and adds the two things those
machines have that an A500 does not: an IDE interface and a PCMCIA
credit-card slot. It is the chip that let an Amiga boot from a hard disk
with nothing plugged into it.

## What Gayle is not

**It is not an IDE controller.** There is no ATA task file in here:
Gayle decodes addresses onto the IDE connector and latches the drive's
interrupt, and the task file lives in the drive. A recreation with a
task file in it is emulating a disk rather than recreating a chip —
which is exactly what minimig's `gayle.v` does, deliberately, because
its job is to present a host file as a drive. The two are not the same
deliverable and this is the other one.

## The memory map

From the region layout minimig records, which the Linux Amiga IDE
driver's constants agree with:

| Address | What |
|---|---|
| `$DA0000` | CS1, 16-bit speed — the task file, fast timing |
| `$DA1000` | CS2, 16-bit speed |
| `$DA2000` | CS1, 8-bit speed — the same registers, slow timing |
| `$DA3000` | CS2, 8-bit speed |
| `$DA8000` | credit-card / IDE interrupt **state** |
| `$DA9000` | IDE interrupt **change** |
| `$DAA000` | IDE interrupt **enable** (only the top bit matters) |
| `$DAB000` | configuration |
| `$DE1000` | the Gayle ID register |

Within a chip-select region, address bits 4..2 pick the ATA register:
data, error/feature, sector count, sector number, cylinder low,
cylinder high, device/head, status/command. The same eight registers
appear at two speeds, and which one software uses is how a slow drive is
accommodated — the *cycle* is stretched, not the register map, which is
why `ide_slow` is an output rather than a wait state.

## The ID register, which is read serially

`$DE1000` returns **one bit at a time out of bit 7**, and a *write*
resets the sequence. Four reads give 1, 1, 0, 1 — so the ID is `$D0`,
and software identifies Gayle by writing the register and then reading
it four times.

Anything that returned a constant would be identified as some other
chip, or as none, and the machine would decide it had no IDE interface.
That makes this the single most load-bearing register in the chip for
booting, and it has a mutation of its own in each direction: a constant
answer, and a sequence that does not reset on a write.

## The interrupt register's clear is inverted

Writing a **zero** to a bit clears it; writing a **one** leaves it
alone. That is the opposite of every other register in the machine.

Get it the usual way round and an interrupt handler either never clears
the interrupt — so the machine livelocks the moment the disk is touched
— or clears bits it did not mean to. The testbench checks both
directions, because a core that ignored writes entirely would pass a
test that only wrote ones.

## The port size, and why there are two Gayles here

The A1200's Gayle ends a cycle with **/DSACK0 and /DSACK1**, not
/DTACK: its 68EC020 asks for up to 32 bits and has to be told how wide
what it reached actually is. The A1200 Rev 2 schematic settles it —
U5 has those two pins (37 and 35) and no /DTACK anywhere.

| Region | Port |
|---|---|
| chip RAM, ROM, the IDE window, the custom chips | 16-bit |
| Gayle's own registers and the ID register | 8-bit |
| anything else | not ready — somebody else answers |

The ROM being 16-bit is why an A1200 fetches a long word from Kickstart
in two cycles and is no faster at it than an A600.

**The A600's Gayle is the same chip on a 68000 bus**, which has no
port-size pins and no such question, so it terminates with /DTACK.
Both are here behind one parameter, with `gayle_a600` as the tie-off
and its own testbench — the arrangement [Super Denise](denise_super.md)
uses — so that neither half is dead code behind a default.

**The decode order matters once there is a size.** Gayle's ID register
is at `$DE1000`, *inside* the `$DE0000`–`$DFFFFF` range the custom chips
answer in, so the specific registers are tested before the range: the
other way round calls a byte-wide register 16 bits wide and the CPU
takes two bytes where one exists. There is a mutation for it.

## /INT2, and the line it shares

The IDE interrupt goes to **/INT2** (PORTS), which is where the Linux
driver expects it — and which is also CIA-A's line. Two drivers, one
wire, and it is why `int2_pull` is a *pull* and not a value: see
[pads.md](pads.md). A push-pull driver here holds off the CIA's
interrupts, which presents as a keyboard that stops working whenever the
hard disk is busy.

## What is not implemented

**The I/O strobes are implemented**, and the pin table is what said how:
there is **one** `_IORD`/`_IOWR` pair for the whole chip (pins 19 and
18), sitting immediately after the chip selects — `_IDE_CS(1)`,
`_ID_CS(2)`, `_SPARE_CS`, `_NET_CS`, `_RTC_CS`. So the **select** says
who answers and the **strobe** says read or write, which is the
economical arrangement a glue chip with one strobe pair is built
around; the PC Card slot shares them, the standard giving its I/O
strobes the same two names.

A drive given `/IOR` without its chip select ignores it, which is why
sharing is safe. What is not safe is asserting one outside the data
phase, because then the strobe arrives before the data on a write — so
both need `/DS`, and the card's *memory* window gets `/OE` and `/WE`
instead.

**The card's own side of the protocol**: its attribute memory, its
configuration registers and the hot-insert sequence it expects. Those
are the card's and the software's, not Gayle's.

**The slot's PINS are implemented**, in `rtl/gayle/gayle_pcmcia.sv` —
23 mutations, all caught — and they were worth doing because they are
not Commodore's to define. Gayle's own specification is a scanned PDF
with no OCR here, but the slot is the **PC Card standard's** and a card
does not know what an Amiga is.

**Two card detects, not one.** This chip used to take a single
`cc_present` input, which threw away exactly what the pins are for:
`_CC_CD(1)` and `_CC_CD(2)` sit at **opposite corners** of the
connector and are both grounded by a card, so neither low is an empty
slot, both low is a card seated square, and *one* low is a card going
in, coming out, or in crooked. A slot that powered up its buffers on
one detect would enable a card whose other row of contacts had not met
yet, which is how a hot-swap slot destroys a card. Both bits are also
readable separately, so software can tell a partial insertion from an
empty slot.

**The buffers need a card and software's permission**, and come up off
with the card held in reset — the only safe power-up state.

**The status pins are read as pins.** Write protect is a switch on the
card's case, battery voltage detect is its own measurement of its own
cell, busy is its current state. Latching any of them reports a
condition the card has moved on from, and for the battery bits that
means reporting a dead cell after the user has changed it. The six bits
land in `$DA8000`, in the positions that used to read as zeros
alongside `cc_present` and the IDE interrupt.

**The memory and I/O strobes are never both.** `/OE` and `/WE` for the
card's memory, `/IORD` and `/IOWR` for its I/O, because a card has two
address spaces and a cycle belongs to one of them. `/REG` picks
attribute memory over common memory, and an I/O cycle counts as a
register cycle, which is what the standard says.

**And nothing strobes an empty slot**, or one whose buffers are off, or
outside the data phase. A strobe into an empty slot is a strobe into a
connector.

**The configuration register's bits.** `$DAB000` is decoded and stored.
What the individual bits do is in the Gayle specification, which is not
readable here (see below).

## Open questions

1. **The register layout as a document.** The Commodore Gayle
   specification exists, but the only copy found is a scanned PDF with
   no OCR available on this machine — so the map above comes from
   minimig's region table and the Linux driver's constants rather than
   from the document. Everything here is consistent with both, and both
   could be wrong in the same way.
2. **Whether the ID sequence is four bits or longer**, and what the
   later bits are. Four is what software reads.
3. **What `$DAB000`'s bits select.** Likely the IDE timing and the
   PCMCIA windows' sizes.
4. **The A600's Gayle versus the A1200's.** Treated as one part here;
   the part numbers differ and nothing found says the logic does.
5. **Whether /INT6 is involved** for the PCMCIA slot, as it is on some
   expansion. /INT2 is what this drives.
