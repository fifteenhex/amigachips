# Super Buster 390539 — the Zorro III bus controller

Status: **core and pads** — 44 checks, 20 mutations, 247 cells / 8 flops.
Verified in simulation only. `rtl/superbuster/superbuster.sv`. **No pin
wrapper**, and the cycle timing is a model rather than a specification
— see "what is known and what is modelled".

Pads: `rtl/superbuster/superbuster_pins.sv` — the electrical layer; the pin
numbering is absent. See [pads.md](pads.md).

Buster's job on a 32-bit backplane. Two things make it a different chip
rather than a bigger one.

## The bus is multiplexed

A Zorro III cycle puts the **address** on the data lines first and the
**data** afterwards, which is how 32 bits of address and 32 of data fit
a connector built for 24 and 16. So a cycle has phases, and something
has to sequence them and latch the address at the right moment. On Zorro
II the address and data had their own pins and there was nothing to
sequence.

    P_IDLE -> P_ADDR -> P_DATA -> P_MULTI
              address   data      more data, same address
              latched   buffers   (a multiple transfer cycle)
              here      on here

**The data buffers must be off during the address phase.** That is the
one rule in this module that is not an inference: the address is on the
same wires, so enabling the data buffers would have two things driving
them. It is the first mutation in the suite.

**The address is latched once**, at the start. Latching it every clock
of the cycle works on a bus where the address stays put and fails on one
where it does not — which is this one, because after the address phase
those wires carry data.

## It has to do both

An A3000's slots take **Zorro II** cards as well, and the same connector
carries both protocols. Which one a cycle uses is decided per cycle, not
per machine, so this chip contains Buster as well as itself — and
contains it by **instantiation**, not by having a second copy of the
same arbiter with the same bugs in it.

A Zorro II cycle has **no address phase at all** and goes straight to
data, and /CCS — the Zorro II strobe — is passed through from /AS,
because a Zorro II card in an A3000 slot still expects /AS to arrive.

**A Zorro II cycle cannot burst.** Multiple transfers are a Zorro III
feature and a Zorro II card has no /MTCR pin, so whatever is on that
wire means nothing; acting on it would put the controller in a state the
card knows nothing about.

## Multiple transfer cycles

The reason a Zorro III card can move a block faster than a Zorro II one:
more data without another address phase. Offered only to a card that has
**claimed** the cycle with /SLAVE — otherwise there is nobody to
transfer with — and ended either by the card stopping asking or by /FCS
rising, because the cycle frame is what owns the bus and not the burst.

## What is known and what is modelled

Stated plainly because it decides how much this core is worth:

**Known.** The arbitration: it is the 68000's three-wire protocol from
the CPU's own manual, unchanged between Zorro II and Zorro III, and it
is [Buster](buster.md) — including the round-robin fairness and the
three conditions for a handover.

**Named but not specified here.** /FCS, /CCS, /SLAVE, /MTCR, /MTACK,
/DOE are the names the Zorro III bus is universally described with, and
the *meanings* used here are those descriptions. What is **not** on this
machine is the *Zorro III Bus Specification* itself, so:

* the **phase lengths** are the simplest self-consistent arrangement,
  not the specified timing. The address phase is one clock here; on the
  real bus its length is a timing specification and a card latches the
  address on /FCS falling.
* the **pinout** is unknown, so the pad layer carries the drive types
  and the signal names and no pin numbers.
* **cycle types** beyond read, write and multiple-transfer — quick
  interrupt cycles, locked cycles, cache-inhibit, the Zorro III
  interrupt acknowledge — are not here at all.

Nothing else in this project depends on any of it, which is the reason
it is safe to have built this much: the arbiter is real and tested, and
the sequencer is a skeleton with its bones labelled.

## Open questions

1. **The Zorro III cycle timing**, as above. This is the one document
   that would turn this from a model into a chip.
2. **Whether /FCS is generated here or by the CPU side.** It is treated
   as an input, which is the arrangement that makes sense if the
   address decode and the cycle start belong to Fat Gary — but a bus
   controller generating its own cycle frame is just as plausible.
3. **Autoconfig.** Zorro III cards configure in the same `$E8xxxx`
   space, and something has to drive the daisy chain. Fat Gary decodes
   the window; who drives /CFGIN is not settled.
4. **Zorro III DMA to chip RAM**, which has to be arbitrated with
   Agnus's slots through Ramsey and Fat Gary.
5. **The revisions.** Super Busters are quoted as revisions 9 and 11,
   with the later one fixing bus-master problems that some cards
   provoke. What changed is not recorded anywhere found so far, and for
   a replacement part that matters.
