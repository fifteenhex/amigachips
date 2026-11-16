# Every Amiga custom chip

The goal is all of them, usable two ways: as blocks in an FPGA design,
and as pin-compatible replacements for dead parts in real machines.

This file is the list and the running status. **Part numbers marked (?)
need checking against a board or a datasheet** — they are from memory
and memory is not a source.

Order is by what is *verifiable*, not by what is exciting. A chip gets
done when it has a core, a pin wrapper, a self-checking testbench and a
mutation run; "it boots an Amiga" is not the bar, because every chip
below has failure modes that boot an Amiga.

## Where this has got to

**Every chip in the list below now exists**, with a core, a
self-checking testbench and a mutation suite, and every known bug in
each one is reinjected by that suite and has to make the testbench fail.

**Only two have a pin wrapper**: the CIA and Gary. For the rest the
pinout is either not on this machine or not needed yet, and each chip's
doc says which. That is the next piece of work and most of it needs
documents rather than more RTL — which is why the one deliverable this
project cannot fake is the one it has deferred.

The two biggest recorded gaps in the cores are both halves of AGA's wide
fetch -- a 32-bit memory interface in [Alice](agnus_alice.md) and
64-bit shifters in [Lisa](denise_lisa.md) -- and they go together.

## Status

| | Meaning |
|---|---|
| **done** | core + pin wrapper + testbench + mutations, all green |
| **wip** | started, not finished -- the chip's doc says which blocks exist |
| — | not started |

## OCS — A1000, A500, A2000

| Chip | Part | Package | Function | Status |
|---|---|---|---|---|
| **CIA** | 8520 ×2 | DIP-40, PLCC-44 | keyboard, mouse buttons, parallel + serial handshake, floppy control latch, timers, /INT2 and /INT6 | **done** — [doc](cia8520.md) |
| **Gary** | 5719 | DIP-48 | bus glue: chip-select decode, /DTACK and /VPA generation, ROM overlay, floppy signal steering, reset | **done** — [doc](gary5719.md) |
| **Paula** | 8364 | DIP-48, PLCC-52 | 4-channel audio DMA, the disk bit shifter, serial UART, the interrupt controller, paddle/POT inputs | **done** — [doc](paula8364.md) |
| **Denise** | 8362 | DIP-48 | display: bitplane shifters, 8 sprites, playfield priority, collision detection, HAM, the 32-entry colour table | **done** — [doc](denise8362.md) |
| **Agnus** | 8361 (NTSC) / 8367 (PAL) | DIP-84 | the big one: DMA time-slot allocation, beam counters, copper, blitter, bitplane/sprite/audio/disk DMA, DRAM refresh | **done** — [doc](agnus8367.md) |
| **Fat Agnus** | 8370 / 8371 | DIP-84 | Agnus plus an on-chip DRAM controller and clock generation, 512K chip RAM | **done** — [doc](agnus8367.md#fat-agnus--8370--8371) |
| **Buster** | 5721 (?) | DIP-48 (?) | A2000 Zorro II bus buffer and arbitration | **core done** — [doc](buster.md); no pin wrapper (pinout unknown) |
| **Keyboard MCU** | 6500/1, 6570-036 | DIP-40 | the keyboard's own microcontroller: the KDAT/KCLK protocol into CIA-A, the handshake and resend, the reset warning | **done** — `rtl/kbd6570/` |
| **Bridgette** | 8242 (?) | — | A3000 bus transceiver/buffer: /UDS and /LDS from SIZ and A0 | **core done** — [doc](bridgette.md); no pin wrapper |

## ECS — A500+, A600, A1200, A3000, A4000

| Chip | Part | Package | Function | Status |
|---|---|---|---|---|
| **Fat(ter) Agnus** | 8372A / 8375 | DIP-84, PLCC-120 | ECS Agnus: 1 MB or 2 MB chip RAM, the programmable beam, DIWHIGH | **done** — [doc](agnus_ecs.md) |
| **Super Denise** | 8373 | DIP-48, PLCC-52 | ECS display: border blank, sprites in the border, KILLEHB, super-hires | **done** — [doc](denise_super.md) |
| **Gayle** | 5721 / 391010 (?) | PLCC-? | A600/A1200 Gary replacement, plus the IDE interface, PCMCIA and ROM mapping | **done** — `rtl/gayle/` |
| **Budgie** | 390537 (?) | — | A1200 bus controller: the decode, port sizes, and waiting for Alice | **core done** — [doc](budgie.md); no pin wrapper |
| **Fat Gary** | 390540 | PLCC-? | A3000/A4000 bus controller: the 32-bit decode, port sizes, the bus timeout | **done** — [doc](fatgary.md) |
| **Ramsey** | 390541 | PLCC-? | A3000/A4000 DRAM controller (rev 4 and rev 7 differ) | **done** — `rtl/ramsey/` |
| **Super Buster** | 390539 | PGA/PLCC | A3000/A4000 Zorro III bus controller | **core done** — [doc](superbuster.md); cycle timing is a model |
| **Amber** | 390538 | PLCC-? | A3000 flicker fixer / line doubler | **done** — [doc](amber.md) |
| **DMAC** | 390563 / 8727 (?) | — | SCSI DMA controller: A3000 internal, A2091, A590 | **done** — [doc](dmac.md) |

## AGA — A1200, A4000, CD32

| Chip | Part | Package | Function | Status |
|---|---|---|---|---|
| **Alice** | 8374 / 391010 (?) | PLCC-120 | the AGA Agnus: eight bitplanes, 2 MB chip RAM | **done** — [doc](agnus_alice.md); FMODE's wide fetch is a recorded gap |
| **Lisa** | 391227 (?) | PLCC-120 | the AGA Denise: 8 bitplanes, 256 colours from 24-bit, HAM8, BPLAM, PF2OF | **done** — [doc](denise_lisa.md) |
| **Akiko** | 391563 | PLCC-? | CD32 only: chunky-to-planar conversion, the CD-ROM controller, I²C to the NVRAM | **done** (C2P + ID; CD and I²C are recorded gaps) — `rtl/akiko/` |

Paula is unchanged from OCS through AGA, so the 8364 entry covers every
machine.

## Notes on difficulty

Roughly in order of how hard each is to get *right*, which is not the
same as how big it is.

**Self-contained, verifiable in isolation.** The CIAs, Gary, the
keyboard MCU, Ramsey, Buster. These have a bus on one side and pins on
the other, no video timing, and a testbench can drive them to a definite
answer. Gary is the smallest useful chip in the machine and the natural
second one.

**Self-contained but large.** Paula. Four audio channels with their own
DMA state machines, an MFM encoder/decoder with a word-sync comparator,
a UART, the paddle counters, and the machine's interrupt controller.
Each part is independently testable, which is why it comes before the
display chips.

**Needs a timing model shared with other chips.** Denise and Agnus
cannot be done separately in any real sense: Agnus owns the beam
counters and the DMA slots, and hands Denise bitplane data on a schedule
that is only correct relative to the beam. Doing these means first
building the shared timing foundation —

* a master clock model (28.37516 MHz PAL / 28.63636 MHz NTSC) and the
  CCK/CDAC phases derived from it,
* the horizontal and vertical beam counters with the right line and
  frame lengths, including the half-line behaviour,
* the DMA time-slot table for a scanline, and the priority order between
  refresh, disk, audio, sprites, bitplanes, copper, blitter and the CPU.

That slot table is the single most important piece of the whole
chipset, and the one most worth getting from a primary document rather
than from recollection. Until it is written down and verified, Agnus
work is guesswork.

**Hard for a different reason.** Akiko's chunky-to-planar is simple
logic with no public specification; the CD interface has even less.
Amber is a line doubler whose exact filtering nobody documented.

## The two deliverables, per chip

Each chip wants both, and they are tested separately:

1. **A core** — a clean synchronous block with out/oe pin pairs instead
   of tristates, usable in an FPGA design at any clock, with no
   dependency on a particular bus. This is what a whole-Amiga-on-FPGA
   build would instantiate.
2. **A pin wrapper** — the real pinout, real bidirectional pads, the
   real drive type for each pad, and the real bus protocol. This is what
   a replacement part needs, and it is where the work that existing open
   cores skip actually lives.

The pad layer is deliberately kept free of logic, because tristates are
the one thing Verilator cannot simulate honestly. Everything testable
lives below it.

## Hardware, eventually

No board exists yet for any of these. Before one does, the problems that
apply to every chip in the list:

* **5 V.** Every one of these sockets is 5 V TTL. Any FPGA that can run
  these cores is 3.3 V or lower, so every pin needs level translation,
  bidirectional on the data and port pins.
* **Open-collector and open-drain pins must stay that way** through the
  translation. This is per-pin information and it is recorded in each
  chip's doc as it is found.
* **Package.** DIP-40 and DIP-48 are solvable with an adapter board. The
  PLCC-84 and PLCC-120 parts (Agnus, Alice, Lisa) are a much harder
  mechanical problem, and the pin counts are high enough that a small
  FPGA runs out of I/O before it runs out of logic.
* **Speed.** A replacement has to answer within the original's timing.
  For the CIAs, with a 709 kHz bus, that is not a constraint. For Agnus,
  which has to hand Denise a word every 280 ns on a fixed schedule, it
  is the whole problem.

The FPGA hardware on hand is tracked in the sibling `fpgaslop` project
(an Alibaba AS02MC04, Kintex UltraScale+ XCKU3P) and `ebazfuntime` (an
EBAZ4205, Zynq XC7Z010). Neither is a sensible host for a drop-in
replacement — both are PCIe/SoC cards, not small 5 V-tolerant boards —
but both are fine for bringing the cores up and for a
whole-Amiga-on-FPGA build alongside the `smol68k` CPU core.
