# Super Buster 390539 — the Zorro III bus controller

Status: **done** — core, pads and the pin numbering — 88 checks, 42 mutations, 605 cells / 51
flops. Verified in simulation only. `rtl/superbuster/superbuster.sv`.

Pads: `rtl/superbuster/superbuster_pins.sv` — the electrical layer **and
the pin numbering** (PLCC-84, all 84 read off the A3000 Rev 9
schematic's sheet 14). See [pads.md](pads.md).

Buster's job on a 32-bit backplane. Two things make it a different chip
rather than a bigger one, and both of them are now **specified** rather
than modelled: the *Zorro III Bus Specification* revision 1.10 (Dave
Haynie, Commodore-Amiga, 20 March 1991) and the Zorro III chapters of
the *A4000/A3000 Hardware Developer Notes* v1.11 are on this machine.
[zorro.md](zorro.md) is the bus itself — the 100-pin slot in all four
modes, the four drive groups, and the cycles quoted from the document;
this file is the chip.

Section numbers below are that specification's.

## Which side of a cycle this chip is on

The first version of this core had it backwards and the specification is
unambiguous (§3.3): **the master drives /MTCR, the slave answers with
/MTACK**. For the ordinary case — the CPU reaching an expansion card —
the bus controller is the master's agent on the backplane: it turns the
68030's cycle into a Zorro III cycle, so it drives /FCS, /MTCR, the
strobes and DOE, and it *receives* /SLAVEn, /MTACK and /DTACK.

A cycle mastered by a card is a pass-through: this core watches it and
drives nothing, which is what `cpu_master` selects and what the pad
layer tri-states on.

## The bus is multiplexed

A Zorro III cycle puts the **address** on the data lines first and the
**data** afterwards, which is how 32 bits of address and 32 of data fit
a connector built for 24 and 16.

    P_IDLE -> P_ADDR -> P_DATA -> P_SHORT
              address   data      another transfer, no new address
              latched   buffers   (a multiple transfer cycle)
              here      on here

**The address is latched on /FCS falling** (§3.1.2), once, and the
master tri-states A31-A8 immediately afterwards. Latching it every clock
of the cycle works on a bus where the address stays put and fails on
this one, because after the address phase those wires carry data.

**The data buffers must be off during the address phase.** The address
is on the same wires, so enabling them would have two things driving
them. They are also off **outside** a cycle, which is why /FCS gates the
enable rather than the state machine clearing it a clock later: a buffer
left on after the cycle frame has gone is driving a bus whose next owner
has already been granted it.

**A Zorro II access keeps its low address.** §3.6: "A Zorro II space
access will cause A8-A23 to remain asserted, rather than being
tri-stated along with A24-A31, as the Zorro III cycle normally does."
A Zorro II card's address pins are not multiplexed, so if the low
address went away with the rest the card would have nothing to decode.
That is `addr_hold`.

## Only one slave may answer

§3.1.2, and this one needs the right *ports* before it can be
implemented at all:

> Only one slave may respond to any given bus address; the bus
> controller will generate a /BERR signal if more than one slave
> responds to an address, or if a single slave responds to an address
> reserved for the local bus (this is called a bus collision, and should
> never happen in normal operation).

/SLAVEn is **non-bussed** (§6.1.4) — one per slot — so the controller
can count the answers. A core that took one bussed /SLAVE signal could
not detect a collision at all, which is why the port is a vector and the
`answers` count is a count.

Both halves are checked, and so is the case that must *not* /BERR: two
cards asserting /SLAVEn between cycles. A card releases it on /FCS
rising, and a controller that reported that as a collision would /BERR
the machine between every pair of cycles.

A cycle **nobody** answers is not a collision — it is a timeout, which
is the next thing along.

## Multiple transfer cycles, and the one-ahead rule

One address phase, then several 32-bit transfers inside the same full
cycle: a page mode over a 256-byte page. The handshake is
`/MTCR` + `/MTACK`, and "if either /MTCR or /MTACK is negated for a
cycle, that cycle will be a basic full cycle".

The rule a model gets wrong, §3.3:

> The master always samples the state of /MTACK on the falling edge of
> /MTCR. If a slave can't support additional short cycles, it negates
> /MTACK one short cycle ahead of time. On the following short cycle,
> the bus master will see that no more short cycles can be handled by
> the slave, and fully terminate the multiple transfer cycle once this
> last short cycle is done.

So the sample is taken when the strobe is **asserted** — /MTCR is active
low, so its falling edge is the start of the short cycle — and it is
*kept*, because it decides what follows the short cycle that is only
then beginning. Reading /MTACK live at the end of a transfer instead
would stop one short cycle early against a card that obeys the rule: the
card drives data into a cycle the controller has stopped waiting for.
There is a check for exactly that sequence and a mutation that makes the
core read it live.

Either side can end it: a master with nothing more to transfer drops
`mt_want`, a slave drops /MTACK, and /FCS rising ends everything because
the cycle frame is what owns the bus and not the burst.

## A Zorro II cycle inside a Zorro III one

§3.6, and this is the **synchronous** part of an asynchronous bus: a
Zorro II cycle is four 7M clocks minimum and every wait state is one
more, however asynchronous the termination signals look. Every edge
below is the document's:

| | |
|---|---|
| /FCS | synchronised on the **falling edge of CDAC** |
| /CCS | driven on the **rising edge of 7M** from that synchronised /FCS |
| /DS3, /DS2 | with /CCS on a **read**; at S4, a 7M edge later, on a **write** |
| DOE | at the start of S4 |
| the automatic /DTACK | at the start of S4, unless XRDY holds it off |
| /DTACK sampling | from the **falling 7M between S4 and S5** |
| the data latch | the **falling 7M between S6 and S7**, where /CCS and /DSn are negated |
| then | /DTACK released, DOE negated, the data bus tri-stated |

Three of those are mistakes a reasonable implementation makes:

* **the CDAC synchroniser is not decoration.** /FCS is asynchronous to
  7M; a controller that drove /CCS at the next rising edge regardless
  would work whenever /FCS arrived early in the period and
  metastability-fail when it did not. The testbench drops /FCS *just
  after* a CDAC edge and requires the rising edge in between to pass
  without /CCS, because any test where /FCS arrives early cannot tell
  the two implementations apart.
* **the data latch is a bus clock after the sampling edge.** Latching at
  the sampling edge takes the data a whole 7M period before the card is
  required to have it there — which works on the bench with a fast card.
* **/DS3 and /DS2 only.** They are the "/UDS and /LDS replacements,
  respectively"; the upper two strobes stay high, because a Zorro II
  card has no use for the top half of a 32-bit bus and must not be told
  it is being addressed.

**XRDY** is how a slow Zorro II card gets wait states without driving
/DTACK itself: it holds off the controller's automatic /DTACK. A card
that drives its own /DTACK ends the cycle whatever XRDY says, which is
the spec's "there are Zorro II signals to delay the
controller-generated /DTACK, or take it over when necessary".

## Zorro III arbitration, which is not 68000 arbitration

§3.4. A Zorro III card **registers** with the controller by asserting
its private /BRn on a rising edge of 7M and negating it on the next one
— a two-edge **strobe**, not a level — and unregisters with the same
strobe. That is the only way a backplane can tell a Zorro III card from
a Zorro II one, which holds its request low for as long as it wants the
bus. A core that treated the request as a level would toggle a Zorro III
card's registration on every bus clock.

A grant buys **one full cycle**, with any number of short cycles inside
it, so the grant does not move while /FCS is low. Scheduling is
round-robin over the registered masters, for the reason the spec gives:
"the bus controller does, however, make sure that all masters are fairly
scheduled so that no starvation occurs, if at all possible".

**A timed-out cycle unregisters its master** — "this guarantees that an
inactive registered master can't drag down the system". Note that this
is deliberately *not* inside the 7M branch of the registration logic:
the end of a cycle is asynchronous to 7M, and when the two coincided the
registration sampling won and the unregistering was lost, which is a
dead card keeping its place in the schedule forever. There is a mutation
that puts the race back.

## It has to do both

An A3000's slot takes a Zorro II card, and the same connector carries
both protocols; which one a cycle uses is decided **by the address**, per
cycle (§1: "All bus cycles start with a 32-bit address, since the full
32-bit address is required for proper cycle typing"). So this chip
contains Buster as well as itself — by **instantiation**, not as a
second copy of the same arbiter with the same bugs in it.

## What is not implemented

~~**Quick interrupts** (§3.5)~~ — **implemented.** A Zorro III card
supplying its own interrupt vector, which the Zorro II chain cannot.
The sequence is in [zorro.md](zorro.md#quick-interrupts); the core runs
it as two phases, `P_IPOLL` and `P_IVEC`.

**/SLAVEn is bidirectional, and only this cycle needs it.** In every
other cycle the cards drive it and the controller counts; in the vector
phase the controller drives **one** of them back. A core with /SLAVEn
as a plain input cannot run this cycle at all — which is worth saying
because that is what this one had until the pin table showed each slot
has its own line.

**The poll must be taken before /MTCR is negated**, because the cards
release /SLAVEn when it is. The first version of this block latched the
answers every clock, so the release overwrote them and a cycle a card
had claimed would have been autovectored. It accumulates now — a card
answers in its own time and two cards need not answer on the same clock
— and freezes before the negation. The mutation suite reinjects that
bug.

**Which of several answering cards is asked is a choice**: the
specification does not say, and the core picks the lowest-numbered
slot. Which one it is matters less than that it is deterministic — a
controller that picked differently from one cycle to the next would
deliver a different card's vector for the same interrupt.

**The interrupt number on A1-A3 is accepted and not used**, and that is
the division of labour the specification describes rather than an
omission: "every card asserting that interrupt and holding a vector
asserts /SLAVEn" — the *card* decodes the number, and the controller's
part is to run the cycle and pick one answer.

**Nobody answering is an autovector interrupt** and the cycle ends
without a vector phase. The timeout is short, which §3.5 is explicit
about: anything slow here delays the autovector response for Zorro II
interrupts as well.

**And an interrupt cycle has no address**, so nothing is latched and no
data buffer comes on. A controller that ran its ordinary address phase
would drive the backplane's address buffers for a cycle that has none.

~~**Bus locking** (§3.2.1)~~ — **implemented.** /LOCK is asserted by a
master at address time and held across cycles, and the controller's
part is to grant that master consecutive full cycles rather than
rotating. A read-modify-write that lost the bus between its halves is
not a read-modify-write, which is the whole point of the signal.

It is checked in the arbiter's rotation, which is the only place the
grant moves — and the testbench checks the grant at **every** step
rather than only at the end: with two masters registered the grant
alternates, so an even number of rotations lands back where it started
and a final-state check cannot tell that from not having moved.

~~**/CINH** (§3.2.2)~~ — **passed through.** The per-cycle cache inhibit
a slave asserts at slave time, arriving on `_CIIN` (18). It is an input
to whatever **caches** and not to this controller, so acting on it here
would be wrong; passing it on is not. It is latched for the whole
cycle, because a cache needs it for the access and not for the one
clock the slave held it.

~~**/WAIT** (pin 22)~~ — **implemented**, which leaves Ramsey and Buster
agreeing at last. The *A4000/A3000 Hardware Developer Notes* §11.1:
"Asserting this signal will disable address decoding of onboard Fast
RAM by the RAMSEY chip and Zorro II/III bus accesses by the BUSTER
chip."

**Disable the decoding, not withhold the acknowledgement.** A
controller that started the cycle and then held it off would have the
backplane driven while the cache was still deciding whether it owned
the address, which is the thing /WAIT exists to prevent. So it is
checked at the one place a cycle begins, and with it asserted no
address is latched and no buffer comes on.

~~**The buffer control set**~~ — **driven.** `_DBOE0/1`, `_ABOE0..2`,
`_D2P`, `_DB16`, `DBLT`: the core's one `doe` and one `ddir` fanned out
onto the pins the package has, which is the same shape of change as
Budgie's /CAS fan-out. A multiplexed bus has the address on it in one
phase and the data in another, so one enable cannot serve both.

What the fan-out is **not** is a relabelling. Two things came out of
doing it:

* **a Zorro II cycle is sixteen bits**, so the upper data buffer and
  the high address group must stay off for one — that bus has D15..D0
  and A23..A1 and nothing above either. A controller that enabled them
  would drive the top half of the backplane from a card with no pins
  there. `_DB16` is where that fact goes on a pin.
* **`_D2P` depends on who is master**, which `ddir` does not capture:
  `ddir` is `rw` and carries the card-master view this core documents
  at its port. The CPU reading takes data *from* the card; a card
  reading takes it *from* Amiga memory, which goes the other way. So
  it is `rw` XOR "a card is master", and getting it wrong points one
  transceiver into another for the whole data phase.

The **grouping** — two data enables, three address — is a reading of
the names and is the part to check against a board. That they must be
separate from each other is what the pin count settles.

~~**Autoconfig** (§8)~~ — **answered, and the answer is that it is not
this chip's.** The chain of /CFGINn and /CFGOUTn runs slot to slot:
they are *connector* pins, and on the A2000 Rev 6 schematic they appear
on the Zorro slot sheet alongside XRDY and the interrupt lines. Super
Buster's package has **no CFGIN or CFGOUT pin at all** — the pin table
is 84 of 84, so that is an absence and not a gap in the reading.

So each card's /CFGOUT feeds the next card's /CFGIN, the first slot's
/CFGIN is driven by the board, and Fat Gary decodes the `$E8xxxx`
window. There is nothing here for the controller to do, which is why
it has no pins for it.

**The specified timings in nanoseconds.** The orders and the edges above
are the document's; the absolute setup and hold times in §5 and the
1993 addendum are not modelled, because this is a synchronous core and
they belong to a pad ring. The one figure worth repeating is that a
Zorro III cycle has no minimum: "The minimum theoretical bus speed is
governed only by setup and hold time requirements for the various bus
signals."

## Open questions

1. **What MS0..MS2 are** (pins 81, 54, 45). "Memory space", on a chip
   whose cycles are typed by address, is the obvious reading; the
   specification's memory space codes arrive on FC0-FC2 at the slot,
   which these are not.
2. **Whether /FCS is generated here or by the CPU side.** Treated as an
   input, with the decode (`z3_cycle`, `local_cycle`) likewise, which is
   the arrangement that makes sense if the address decode belongs to Fat
   Gary. §3.1.2 has the *master* asserting /FCS, and for a CPU cycle the
   master's agent is this chip — so on the real part it is probably an
   output for CPU cycles and an input for card-mastered ones, which is
   also why the spec puts it in the tri-stated group.
2. **The timeout period**, which §3.4 requires to exist and does not
   give. A parameter here.
3. **Whether the registration strobe is debounced** against a card that
   holds /BRn for slightly more or less than one 7M period.
4. **Zorro III DMA to chip RAM**, which has to be arbitrated with
   Agnus's slots through Ramsey and Fat Gary.
5. **The revisions.** Super Busters are quoted as revisions 9 and 11,
   with the later one fixing bus-master problems that some cards
   provoke. What changed is not recorded anywhere found so far, and for
   a replacement part that matters.
