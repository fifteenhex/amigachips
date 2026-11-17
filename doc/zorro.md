# The Zorro bus — II and III

The two expansion buses this project's bus controllers sit on:
[Buster](buster.md) runs Zorro II in the A2000, and
[Super Buster](superbuster.md) runs Zorro III in the A3000 and A4000.
This file is the bus itself, so the two chip docs do not each carry half
of it.

**Source, and this one is primary.** *The Zorro III Bus Specification*,
document revision 1.10, Dave Haynie, Commodore-Amiga, 20 March 1991,
plus its 1993 addendum, and the Zorro III chapters of the *A4000/A3000
Hardware Developer Notes* v1.11, which are the same text with the local
bus and video slot added. Local copies, fetched with Daniel's
permission, are in `/workspace/files/amigachips-refs/zorro/`.

Everything on this page is from that document. Where this project's RTL
previously **guessed** at something the spec settles, the guess is named
below and the RTL and its comments have been corrected — the two that
mattered are `/OWN` (open collector, which was pushed-pulled here) and
`/MTACK` (an ordinary tri-state bus signal, which was open-drained
here).

## The connector

**100 pins, one piece, and the same connector for both buses** — which
is why every A3000 slot is a 32-bit slot. A Zorro III card tells itself
apart from a Zorro II one by the `SenseZ3` pin (91), which is Ground on
a Zorro II backplane.

The signal on a pin depends on the bus mode *and*, in Zorro III, on the
phase of the cycle: the address and data buses are multiplexed, so pin
30 is A8 at address time and D0 at data time.

| Pin | Physical | Zorro II | Zorro III address | Zorro III data |
|---|---|---|---|---|
| 1 | Ground | Ground | Ground | Ground |
| 2 | Ground | Ground | Ground | Ground |
| 3 | Ground | Ground | Ground | Ground |
| 4 | Ground | Ground | Ground | Ground |
| 5 | +5VDC | +5VDC | +5VDC | +5VDC |
| 6 | +5VDC | +5VDC | +5VDC | +5VDC |
| 7 | /OWN | /OWN | /OWN | /OWN |
| 8 | -5VDC | -5VDC | -5VDC | -5VDC |
| 9 | /SLAVEN | /SLAVEN | /SLAVEN | /SLAVEN |
| 10 | +12VDC | +12VDC | +12VDC | +12VDC |
| 11 | /CFGOUTN | /CFGOUTN | /CFGOUTN | /CFGOUTN |
| 12 | /CFGINN | /CFGINN | /CFGINN | /CFGINN |
| 13 | Ground | Ground | Ground | Ground |
| 14 | /C3 | /C3 Clock | /C3 Clock | /C3 Clock |
| 15 | CDAC | CDAC Clock | CDAC Clock | CDAC Clock |
| 16 | /C1 | /C1 Clock | /C1 Clock | /C1 Clock |
| 17 | /CINH | /OVR | /CINH | /CINH |
| 18 | /MTCR | XRDY | /MTCR | /MTCR |
| 19 | /INT2 | /INT2 | /INT2 | /INT2 |
| 20 | -12VDC | -12VDC | -12VDC | -12VDC |
| 21 | A5 | A5 | A5 | A5 |
| 22 | /INT6 | /INT6 | /INT6 | /INT6 |
| 23 | A6 | A6 | A6 | A6 |
| 24 | A4 | A4 | A4 | A4 |
| 25 | Ground | Ground | Ground | Ground |
| 26 | A3 | A3 | A3 | A3 |
| 27 | A2 | A2 | A2 | A2 |
| 28 | A7 | A7 | A7 | A7 |
| 29 | /LOCK | A1 | /LOCK | /LOCK |
| 30 | AD8 | A8 | A8 | D0 |
| 31 | FC0 | FC0 | FC0 | FC0 |
| 32 | AD9 | A9 | A9 | D1 |
| 33 | FC1 | FC1 | FC1 | FC1 |
| 34 | AD10 | A10 | A10 | D2 |
| 35 | FC2 | FC2 | FC2 | FC2 |
| 36 | AD11 | A11 | A11 | D3 |
| 37 | Ground | Ground | Ground | Ground |
| 38 | AD12 | A12 | A12 | D4 |
| 39 | AD13 | A13 | A13 | D5 |
| 40 | Reserved | (/EINT7) | Reserved | Reserved |
| 41 | AD14 | A14 | A14 | D6 |
| 42 | Reserved | (/EINT5) | Reserved | Reserved |
| 43 | AD15 | A15 | A15 | D7 |
| 44 | Reserved | (/EINT4) | Reserved | Reserved |
| 45 | AD16 | A16 | A16 | D8 |
| 46 | /BERR | /BERR | /BERR | /BERR |
| 47 | AD17 | A17 | A17 | D9 |
| 48 | /MTACK | (/VPA) | /MTACK | /MTACK |
| 49 | Ground | Ground | Ground | Ground |
| 50 | E | Clock E | Clock E | Clock E |
| 51 | /DS0 | (/VMA) | /DS0 | /DS0 |
| 52 | AD18 | A18 | A18 | D10 |
| 53 | /RESET | /RST | /RESET | /RESET |
| 54 | AD19 | A19 | A19 | D11 |
| 55 | /HLT | /HLT | /HLT | /HLT |
| 56 | AD20 | A20 | A20 | D12 |
| 57 | AD22 | A22 | A22 | D14 |
| 58 | AD21 | A21 | A21 | D13 |
| 59 | AD23 | A23 | A23 | D15 |
| 60 | /BRN | /BRN | /BRN | /BRN |
| 61 | Ground | Ground | Ground | Ground |
| 62 | /BGACK | /BGACK | /BGACK | /BGACK |
| 63 | AD31 | D15 | A31 | D31 |
| 64 | /BGN | /BGN | /BGN | /BGN |
| 65 | AD30 | D14 | A30 | D30 |
| 66 | /DTACK | /DTACK | /DTACK | /DTACK |
| 67 | AD29 | D13 | A29 | D29 |
| 68 | READ | READ | READ | READ |
| 69 | AD28 | D12 | A28 | D28 |
| 70 | /DS2 | /LDS | /DS2 | /DS2 |
| 71 | AD27 | D11 | A27 | D27 |
| 72 | /DS3 | /UDS | /DS3 | /DS3 |
| 73 | Ground | Ground | Ground | Ground |
| 74 | /CCS | /AS | /CCS | /CCS |
| 75 | SD0 | D0 | Reserved | D16 |
| 76 | AD26 | D10 | A26 | D26 |
| 77 | SD1 | D1 | Reserved | D17 |
| 78 | AD25 | D9 | A25 | D25 |
| 79 | SD2 | D2 | Reserved | D18 |
| 80 | AD24 | D8 | A24 | D24 |
| 81 | SD3 | D3 | Reserved | D19 |
| 82 | SD7 | D7 | Reserved | D23 |
| 83 | SD4 | D4 | Reserved | D20 |
| 84 | SD6 | D6 | Reserved | D22 |
| 85 | Ground | Ground | Ground | Ground |
| 86 | SD5 | D5 | Reserved | D21 |
| 87 | Ground | Ground | Ground | Ground |
| 88 | Ground | Ground | Ground | Ground |
| 89 | Ground | Ground | Ground | Ground |
| 90 | Ground | Ground | Ground | Ground |
| 91 | SenseZ3 | Ground | SenseZ3 | SenseZ3 |
| 92 | 7M | E7M | 7M | 7M |
| 93 | DOE | DOE | DOE | DOE |
| 94 | /IORST | /BUSRST | /IORST | /IORST |
| 95 | /BCLR | /GBG | /BCLR | /BCLR |
| 96 | Reserved | (/EINT1) | Reserved | Reserved |
| 97 | /FCS | No Connect | /FCS /FCS |  |
| 98 | /DS1 | No Connect | /DS1 /DS1 |  |
| 99 | Ground | Ground | Ground | Ground |
| 100 | Ground | Ground | Ground | Ground |

Pins 1-4 are Ground; the spec's table is split by a page break there
and the extraction above fills them in, which is the only value on this
page not read directly off the document.

## The four drive groups (spec §6.1)

This is the part a pad layer exists to get right.

**Standard — actively driven, tri-stated when ownership changes**, with
F-series drivers and a 220 Ω/330 Ω thevenin terminator on the
backplane:

> /FCS, /CCS, /DS0-/DS3, /LOCK, A2-A7, AD8-AD31, SD0-SD7, READ,
> FC0-FC2, DOE, /IORST, /BCLR, /MTCR, /MTACK

**Clocks — driven by the backplane**, source-terminated, one load per
card: /C3, CDAC, /C1, 7M, E.

**Open collector — the backplane pulls them high and a card only ever
drives low**:

> /OWN, /BGACK, /CINH, /BERR, /DTACK, /RESET, /INT2, /INT6, /HLT

**Non-bussed — one per slot**, with the backplane providing the pullup
or pulldown: /CFGINn, /CFGOUTn, /BRn, /BGn, SenseZ3, /SLAVEn.

So in this project's terms: the open-collector nine are `pull` outputs
and never driven high, the standard group is a tri-state with an enable,
and the per-slot grants are ordinary outputs into a backplane pullup.
See [pads.md](pads.md).

## A Zorro III cycle (spec §3.1.2)

Fully asynchronous — **there is no bus clock in a Zorro III cycle**. The
Zorro II clocks are still running on the connector and have nothing to
do with it. Every event is a strobe, and master and slave take turns.

**Address phase.** The master drives the 32-bit address and the memory
space code on FC0-FC2, then asserts `/FCS`. Slaves latch the address on
**the falling edge of /FCS**, and the master tri-states AD31-AD8
shortly after — only A31-A8 need latching, because A7-A2 and the FC
codes are not multiplexed. A slave that recognises the address asserts
`/SLAVEn`.

**Only one slave may answer.** If two do, or if one answers an address
reserved for the local bus, **the bus controller asserts /BERR** — a bus
collision, which should never happen in a working machine. That is Super
Buster's job and is a behaviour, not a wire.

**Data phase.** The master asserts `DOE`.

* *read*: the master drives at least one `/DSn` to say how wide the
  transfer is; the slave drives data and then `/DTACK`; the master ends
  the cycle by negating `/FCS`, at which point the slave releases
  `/SLAVEn` and its data.
* *write*: the master drives data and then `/DSn`; the slave takes the
  data and asserts `/DTACK`. **The master does not sample /DTACK until
  after the data strobes are asserted**, so a slave may assert it any
  time after `/FCS` — which is how a fast slave gets a zero-wait write.

**Cachable slaves must always supply all 32 bits**, whatever the data
strobes asked for.

Two per-cycle modifiers: `/LOCK`, asserted by the master at address time
and held across cycles for hardware semaphores, and `/CINH`, asserted by
the **slave** at slave time to say this cycle must not be cached.

## Multiple transfer cycles (spec §3.3)

The multiplexing costs time, and this is the mode that buys it back: one
address phase, then several 32-bit transfers inside the same full cycle.
It is a page mode over a **256-byte page**, with fully random access
inside it.

1. the master asserts `/MTCR` **with** `/FCS` at address time;
2. the slave asserts `/SLAVEn`, and `/MTACK` too if it can do multiple
   transfers. **If either /MTCR or /MTACK is missing, the cycle is an
   ordinary full cycle**;
3. the first transfer runs as usual (DOE, /DSn, data, /DTACK);
4. then the master negates `/DSn` and `/MTCR` but **holds /FCS and
   DOE**, and the slave holds `/SLAVEn`. That is a *short cycle*.
5. in a short cycle the master changes A7-A2 (and READ, if it likes) and
   asserts `/MTCR`; `/DSn` goes with `/MTCR` on a read and slightly
   after it on a write; the slave answers with data and `/DTACK`.

**The master samples /MTACK on the falling edge of /MTCR**, and a slave
that cannot take another short cycle negates `/MTACK` **one short cycle
ahead of time**. That one-ahead rule is the whole handshake: a
controller that sampled at the end instead would run one short cycle too
many into a slave that had already said no.

## Zorro III arbitration (spec §3.4)

Nothing to do with 68000 arbitration in spite of the names. A card
**registers** by asserting its private `/BRn` on a rising edge of 7M and
negating it on the next one — a two-edge strobe, not a level — and
unregisters the same way. The controller grants with `/BGn`, which buys
**one full cycle** (any number of short cycles inside it), and negates
`/BGn` shortly after the master asserts `/FCS` unless it means to grant
more. Only a locked bus forces multiple grants.

The controller drives `/OWN` and `/BGACK` itself: they matter for bus
management and Zorro II support, not for the Zorro III master. A bus
timeout **unregisters** the master whose cycle timed out, so a dead card
cannot drag the machine down. A master that sees `/BERR` retries the
cycle once and then gives up to software.

## Zorro II inside Zorro III (spec §3.6)

Every cycle starts as a Zorro III cycle, and the mapping logic inscribes
a Zorro II cycle inside it when the address is in Zorro II space. This
is the one part of Zorro III that **is** synchronous, because Zorro II
is: a minimum cycle is four bus clocks and every wait state is one more,
however asynchronous the termination signals look.

| | |
|---|---|
| a Zorro II space access | **A8-A23 stay driven** instead of being tri-stated with A24-A31 |
| /FCS | synchronised on **the falling edge of CDAC** |
| /CCS (Zorro II's /AS) | driven on the **rising edge of 7M** from that synchronised /FCS |
| /DS3, /DS2 (its /UDS, /LDS) | with /CCS on a read; on the **next rising 7M**, at S4, on a write |
| DOE | asserted at the start of S4 |
| the automatic /DTACK | driven at the start of S4 |
| /DTACK sampling | from the **falling 7M between S4 and S5**, wait states until it arrives |
| the data latch | **falling 7M between S6 and S7**, where /CCS and /DSn are negated |
| then | /DTACK released, DOE negated, the data bus tri-stated |

A Zorro II card need not drive `/DTACK` at all — the controller makes
one — and there are Zorro II signals (XRDY on pin 18) to delay the
controller's.

**No Zorro III device may answer a Zorro II access in Zorro III mode.**
The two cycle types use the same pins for different things, so a card
that got it wrong is buffer contention, not a wrong answer.

## Quick interrupts (spec §3.5)

A Zorro III card can supply its own interrupt vector, which the Zorro II
chain cannot. The controller starts an interrupt vector cycle with
`/FCS` and `/MTCR`, FC code 7 (CPU space), CPU space type 15 on
A16-A19, and the interrupt number on A1-A3 — **A1 being on the /LOCK
pin**, as in a Zorro II cycle. Interrupts 2 and 6 are defined.

* *polling phase*: every card asserting that interrupt and holding a
  vector asserts `/SLAVEn`; `/MTCR` is then negated and they all release
  it. The cycle does not end.
* *vector phase*: the controller asserts **one** `/SLAVEn` back, with
  `/MTCR` and `/DS0` and no address. That card drives its 8-bit vector
  on logical D0-D7 — **physically AD15-AD8** — and `/DTACK`.

The autovector timeout is short, because anything slow here delays the
autovector response for Zorro II interrupts.

## What this project does with it

| | Where |
|---|---|
| Zorro II arbitration, the buffer turnaround | [buster.md](buster.md) |
| Zorro III arbitration, the multiplexed cycle, multiple transfers, Zorro II compatibility | [superbuster.md](superbuster.md) |
| the drive types at the pins | [pads.md](pads.md) |

The chips' own **package** pinouts are still absent: this document gives
the *slot*, which is what a card or an FPGA backplane needs, and says
nothing about which pin of a 160-pin Super Buster carries `/FCS`.
