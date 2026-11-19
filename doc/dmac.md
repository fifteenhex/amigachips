# DMAC 390563 / 8727 — SCSI DMA

Status: **done** — core, pads and the A3000 part's pin numbering — 80
checks (61 + 19), 35 mutations (29 + 6),
1450 cells / 403 flops. Verified in simulation only. `rtl/dmac/dmac.sv`,
with `dmac_a3000.sv` for the A3000's wiring.

Pads: `rtl/dmac/dmac_pins.sv` — the electrical layer, and the **A3000
part's** pin numbering (PLCC-84, from the A3000 Rev 9 schematic). One
wrapper covers both variants; the A590/A2091's 8727 has a 68000 bus
where the A3000's has a 68030's, and its numbering is not in any
document here. See [pads.md](pads.md).

Commodore's DMA controller, sitting between a WD33C93 SCSI chip and the
Amiga bus. The SCSI chip hands over one byte at a time on request; the
bus wants words, and would rather have them in bursts. The DMAC is the
thing in between: a FIFO, an address counter that walks through memory
on its own, and the bus mastering to get there. Used in the **A590**,
the **A2091** and the **A3000**'s internal SCSI.

Without it the CPU would copy every byte — which is exactly what the
A590's XT side does, and why it is so much slower than the SCSI side of
the same board.

## Where the specification came from

There is no datasheet on hand. What there is, on this machine, is the
Linux driver — `drivers/scsi/a2091.{c,h}` and `a3000.{c,h}` — which is a
*behavioural* specification of the parts software depends on, written by
people with the hardware. Everything below is from those files, and
where they are silent this doc says so.

**The driver's two sequences are the specification**, and the testbench
is built out of them:

```
start:  CNTR = PDMD | INTEN (| DDIR to write)
        ACR  = the physical address
        ST_DMA = 1

stop:   CNTR = PDMD (| DDIR)          -- interrupts off
        if reading:  FLUSH = 1; spin until ISTR & FE_FLG
        CINT = 1
        SP_DMA = 1
        CNTR = PDMD | INTEN
```

## The registers

Byte offsets from the board's base. **The two drivers give two
different maps**, and both are implemented — `A3000` selects.

| A2091/A590 | A3000 | Name | |
|---|---|---|---|
| `$40` | `$1E` | ISTR | read: interrupt status |
| `$42` | `$0A` | CNTR | read/write: control |
| `$80` | `$04` | WTC | 32-bit word transfer count |
| `$84` | `$0C` | ACR | 32-bit address count |
| `$8E` | `$02` | DAWR | write: /DACK width |
| `$91` | `$41` | SASR | the WD33C93's address register |
| `$93` | `$43` | SCMD | the WD33C93's data register |
| `$E0` | `$12` | ST_DMA | write: start |
| `$E2` | `$3E` | SP_DMA | write: stop |
| `$E4` | `$1A` | CINT | write: clear interrupt |
| `$E8` | `$16` | FLUSH | write: empty the FIFO to memory |

The two maps do not overlap anywhere, so a core built to the wrong one
is simply silent where the driver looks — which is the easy failure.

**Nine of the eleven A3000 offsets in that column used to be wrong**,
and that is worth more space than the fix. They were *transcribed* from
`struct a3000_scsiregs` instead of *counted out* of it, so every
register after the first landed too low — by two, or four, or fourteen
— and the testbench was transcribed from the same reading, so it agreed.
A core and a testbench that share a misunderstanding check nothing, and
this is the cleanest example of it in the project: 20 passing checks,
a map no driver could use.

Counting it out, which is what the comment in `dmac.sv` now shows:

```
pad1[2] $00  DAWR u16 $02  WTC u32 $04  pad2[2] $08  CNTR u16 $0A
ACR u32 $0C  pad3[2]  $10  ST_DMA  $12  pad4[2] $14  FLUSH    $16
pad5[2] $18  CINT     $1A  pad6[2] $1C  ISTR    $1E  pad7[30] $20
SP_DMA  $3E  pad8     $40  SASR u8 $41  pad9    $42  SCMD u8  $43
```

The A2091 column was right all along, and counting its struct out the
same way says so. Two witnesses agree on the corrected A3000 column:
the struct, and `hw/m68k/a3000_sdmac.c` in the qemu-amiga tree, which
boots Workbench 3.1 off a SCSI disk through Kickstart's own
`scsi.device`.

**CNTR's bits move with the map too**, and that is the part nothing on
hand explains:

| | A2091 | A3000 | |
|---|---|---|---|
| TCEN | 7 | 5 | terminal count enable |
| PREST | 6 | 4 | peripheral reset |
| PDMD | 5 | 3 | peripheral DMA mode |
| INTEN | 4 | 2 | interrupt enable, gates /INT2 |
| DDIR | 3 | 1 | 1 = memory to device |
| IO_DX | — | 0 | A3000 only, undocumented |

**ISTR** is the same in both:

| Bit | Name | |
|---|---|---|
| 8 | INTX | the A590's XT controller |
| 7 | INT_F | the state of the board's interrupt output |
| 6 | INTS | the SCSI chip's own interrupt |
| 5 | E_INT | end of process: WTC reached zero with TCEN set |
| 4 | INT_P | an interrupt is pending |
| 3 | UE_INT | under-run |
| 2 | OE_INT | over-run |
| 1 | FF_FLG | the FIFO is full |
| 0 | FE_FLG | the FIFO is empty |

The driver's own test for "this interrupt is mine" is
`(ISTR & (INT_F | INT_P)) && (ISTR & INTS)`, so **INT_P** is "something
is pending" and **INT_F** is the pin — the pending state gated by
INTEN. That reading makes the driver's test work either way round,
which is presumably why it is written like that.

## FLUSH and FE_FLG are a handshake

This is the one piece of the chip's behaviour the driver positively
depends on: it writes FLUSH and **spins on FE_FLG**. So FE_FLG means
"the flush has finished", not "the FIFO happens to be empty".

A core where it means the latter lets the driver through early on the
occasions when the FIFO was already empty, and the last words of the
transfer are then still inside the chip. The disk ends up with a few
corrupt blocks rather than a controller that visibly fails, which is
the worst way for this to go wrong. The testbench stalls the memory so
the flush *cannot* finish and checks that FE_FLG stays clear.

**An odd trailing byte is still flushed.** A transfer of three bytes
puts two in a word and holds the third; the flush writes it as a half
word, because the SCSI chip's own count is what tells software how much
of it was real. Dropping it loses the last byte of every odd-length
transfer.

## Byte order

The first byte off the SCSI bus is the **top** half of the first word in
memory. This is a big-endian machine, and getting it the other way round
swaps every pair of bytes on the disk — a filesystem that is almost
readable, which takes much longer to diagnose than one that is not.

**ACR advances by two bytes per word**, since it is a byte address.

## The A3000's SCSI registers are a WINDOW, not two addresses

The pin table says this part has **A2-A6 and no A1** — 84 of 84 pins,
and the only address pins on the package are those five, which are
inputs. So it cannot tell `$41` from `$43`. What it has is `/CSS`,
`/IOR` and `/IOW`: it selects the WD33C93 for the upper half of its
window, and the **board** wires A1 to that chip's own register select.

Kickstart 3.1's `scsi.device` uses it. It writes SASR at **`$49`** and
reads it back there in its interrupt handler, having written SCMD at
`$43` — the same two registers through two different addresses, in the
same routine. A core that decoded `$41` and `$43` exactly answered
nothing the ROM asked: the SCSI chip never saw a command, the ROM
waited for an interrupt that could not be acknowledged, and the machine
sat at a black screen with no disk.

Found by putting the chip into an emulator in place of a C model that
had the mirrors, and watching what the ROM touched. The testbench now
sweeps seven addresses across the window, and four mutations put the
exact decode (and three other ways of getting the window wrong) back.

## Two defects worth recording

Both found by mutation, both of the kind that gives scrambled data
rather than a failure:

1. **The FIFO count moved in two separate assignments** — one for the
   push, one for the pop. A push and a pop can land on the same clock
   (the device hands over a byte while the memory acknowledges a word),
   the later assignment wins, and the other movement is lost. A
   transfer then arrives about half-length. The count is now decided
   once from both.

2. **The flush of an odd trailing byte popped a FIFO word that was
   never there.** The count underflowed to its maximum and the chip
   wrote the whole FIFO out again, and again — 32 writes where one was
   wanted. A write now carries a flag saying whether it came from the
   FIFO.

## What is not implemented

~~**DAWR**~~ — **implemented.** It sets the width of the /DACK pulse,
and the excuse for not building it was that a pulse width is "a timing
property rather than a behaviour". That is the same argument Paula's
write precompensation was excused with and it is no better here: a
clock is a clock, and holding a signal for N of them is as expressible
as holding it for one.

**The unit is a parameter**, because that is the part no document on
hand gives — DAWR is quoted as being in "some unit of the bus clock".
`DAWR_UNIT` defaults to one, which is the natural reading.

**DAWR zero engages nothing**, and that is load-bearing rather than
tidy. With the hold loaded even to one, the acknowledgement outlasts
the request by a clock, and anything watching /DACK to decide when to
hand over the next byte sees an extra one. So a machine that never
writes DAWR gets exactly the single-clock pulse this core always had,
bit for bit — which is also why every existing test still passes
unchanged.

**And the byte moves on the FIRST clock of the pulse.** A device that
saw the data move again on each clock of a wide acknowledgement would
transfer the same byte several times: with DAWR 3 that is four copies
and a transfer four times as long as the driver asked for. The
testbench measures it in *words written to memory*, which is the only
place the duplication would show.

**The A3000 part's 32-bit bus is implemented.** The pin table settles
it: D0–D31 with a 68030 slave interface — SIZE1, R/W, /AS, /DS,
/DSACK1, /DSACK0, /STERM — where an A2091's is a 68000's /UDS and
/LDS. So the two variants differ in their *bus* as well as in their
register map, and `dmac_a3000` used to differ only in the map.

The registers are 16 bits, so they are **a 16-bit port on a 32-bit
bus**, which on a 68030 means **D31..D16**: the CPU aligns every
operand to the most significant end of the transfer. That is the rule
[bridgette.md](bridgette.md) works out, and this is the third chip here
to need it. The cycle is acknowledged with **/DSACK1 asserted and
/DSACK0 released** — the pair the other way round tells the CPU the
port is 8 bits and it comes back for the other halves of everything,
which works at half the speed and gets blamed on the drive.

**/STERM is never asserted**, and that follows rather than being
chosen: /STERM is the synchronous termination of a *32-bit* port, and a
16-bit port cannot use it. Asserting both would tell the CPU two
different things about one cycle.

**IO_DX** (A3000 CNTR bit 0) is stored and read back. What it does is
not documented anywhere found so far — **blocked**, not unbuilt.

**The WD33C93 itself.** It is a second-party part (Western Digital), not
a Commodore custom chip, so it is out of scope here: the DMAC decodes
SASR and SCMD and passes the access through, which is what the real
chip does. A whole-A2091-on-FPGA build needs a WD33C93 core as well.

**The A590's XT (ST-506) side.** Its interrupt reaches ISTR bit 8 and is
tested; the XT controller is a third-party part and is not here.

**Bus mastering proper.** This core asks for a memory access and waits
for an acknowledgement; in a real machine that means requesting the bus
from Buster or Fat Gary and waiting for /BGACK. The arbitration belongs
to those chips and the interface here is deliberately the simple one.

## Open questions

1. **Why the CNTR bit positions differ between the A2091 and the
   A3000.** Both drivers were written by the same person for the same
   chip, so one of three things is true: the two boards use different
   DMAC revisions, the A3000 wires the register differently, or one of
   the headers has a bug that no one noticed because each driver only
   ever talks to its own board. Settling it needs a board or a
   datasheet. Both layouts are implemented for that reason.
2. **The FIFO's depth.** Not documented anywhere found so far; a
   parameter, default 16 words. The behaviour does not depend on it,
   only how long the bus may be busy before an over-run.
3. **What UE_INT and OE_INT really mean** beyond "under-run" and
   "over-run" — in particular whether they stop the transfer or merely
   record it. This core records them and keeps going.
4. **Whether ST_DMA, SP_DMA, CINT and FLUSH look at the value written.**
   The driver always writes 1; this core does not look.
5. **Whether terminal count STOPS the transfer or only interrupts.**
   TCEN is documented as "interrupt when WTC reaches zero", and that
   is what this core does: it raises `E_INT` and goes on acknowledging
   /DRQ. Nothing in a real machine notices, because what ends a
   transfer there is the WD33C93's own transfer count — but the C
   model of this chip in the qemu-amiga tree, which boots Workbench
   off a SCSI disk, stopped the transfer at terminal count, so one of
   the two is doing something the hardware does not. Noticed when the
   chip replaced that model and the bridge's own test asked for eight
   bytes and got thirty-two.
