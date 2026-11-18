# Buster 5721 — the A2000's Zorro II bus controller

Status: **done** — core, pads and the pin numbering — 42 checks, 18
mutations, 207 cells / 4 flops.
Verified in simulation only. `rtl/buster/buster.sv`.

Pads: `rtl/buster/buster_pins.sv` — the electrical layer **and the pin
numbering**: 44 pins of a DIP-48 from the A2000 Rev 6 schematic, the
four not drawn being the supply positions. See [pads.md](pads.md).

It settles the slot count: **five**, not seven — `_BR1.._BR5`,
`_BG1.._BG5` and `_SLAVE1.._SLAVE5`, which is what an A2000's backplane
has and what the A3000's Super Buster has too. `SLOTS` is the
parameter.

What Buster is for: letting something other than the CPU drive the bus.
A Zorro II card — a SCSI controller, an Ethernet card, a framebuffer —
can be a bus master, and when several of them want the bus at once
somebody has to decide. That somebody is Buster.

## The three wires, which are the 68000's own

The protocol is bus arbitration straight out of the *M68000 User's
Manual*, which makes it the part of this chip that is documented rather
than inferred:

| | |
|---|---|
| **/BR** | a master asks for the bus |
| **/BG** | the CPU says "you may have it after this cycle" |
| **/BGACK** | a master says "I have it" |

And the rules, which are what the implementation actually is:

* The CPU asserts /BG as soon as it sees /BR, but that is **a promise,
  not a handover** — it may still be in the middle of a cycle.
* A master may only take the bus when **/AS is negated** (the current
  cycle has finished), **/DTACK is negated** (so has the one before
  it), and **/BGACK is negated** (nobody else has it). Taking it earlier
  means two devices driving the address bus at once.
* /BG comes down once /BGACK is asserted. Holding it afterwards lets a
  second card think it was granted too.

An arbiter that checks fewer of those three conditions works on a quiet
machine and fails on a busy one, which is the difficulty with the whole
subject: the failures need two masters and a loaded bus, which is
exactly what a hand-written check does not produce by accident. Each of
them is a mutation in the suite.

## Round robin, not fixed priority

The point of the chip as far as a user is concerned. With a card in a
low slot asking continuously, a fixed-priority arbiter grants it every
time and the high slot never transfers at all — a busy SCSI card in slot
1 stops an Ethernet card in slot 4 from working, and the Ethernet card
gets the blame.

So grants go round in order, starting **after** whoever went last. Two
details that each took a check of their own:

* the arbiter has to **remember** who went last;
* and start **after** them rather than at them. Starting at the last
  winner grants the same card for ever when it keeps asking — and a
  test where each winner withdraws its request will not notice,
  because then the last winner is not asking. A card that holds /BR up
  across transfers is not exotic: a DMA controller with a queue of work
  does exactly that. So the testbench does it both ways.

**A card may withdraw its request** before taking the bus, and the
arbiter has to cope: waiting for /BGACK for ever would hang the machine,
and it would hang it in a way that looks like the card's fault.

## The buffers

Somebody has to turn the transceivers round when the bus changes hands.

* **/OWN** is "a card has the bus", which is /BGACK — the card asserts
  that when it takes over and releases it when it is done. Deriving
  /OWN from the *grant* instead is wrong: the grant is a promise and
  comes down as soon as the card acknowledges.
* **the data buffers** are enabled during a cycle and disabled between
  cycles, so two drivers can never meet in the middle of a handover.
* **direction** follows R/W as driven by whoever has the bus — which is
  why R/W is an input here rather than something derived.

## What the Zorro specification settled

The *Zorro III Bus Specification* §6.1 covers **both** buses, because
they share the 100-pin connector, and it answers three of the questions
this file used to ask. See [zorro.md](zorro.md) for the whole slot
pinout and the drive groups; what applies here:

* **each slot has its own /BRn and /BGn** — they are in the
  "non-bussed" group, "slot specific... each slot has its own copy",
  with the backplane providing the pullups. So the per-slot pairs
  modelled here are the real arrangement and not a guess, and a
  daisy chain was never it.
* **/OWN is open collector**, not push-pull, which this project had
  wrong until the document was read. So is /BGACK, and so are /DTACK,
  /BERR, /RESET, /HLT, /CINH, /INT2 and /INT6.
* **DOE is a standard bussed signal** driven by the backplane; the
  direction control for the transceivers is the board's and not a
  connector signal.

The A2000's own Buster pinout — which pin of the package carries each
of those — is still absent.

## What needs a document

The arbitration protocol above is solid. These are not:

1. **The buffer control signals' real names and polarities.** `doe` is
   the connector's DOE; `ddir` here is named from what the board
   physically needs, because the direction control is not a connector
   signal and nothing found names Buster's version of it.
2. **Whether Buster has anything to do with the autoconfig daisy
   chain.** /CFGINn and /CFGOUTn are per-slot signals in the spec's
   non-bussed group, wired between slots; something has to start the
   chain and the document does not say what.
3. **Whether Buster generates /BERR on a bus timeout** the way Fat Gary
   does on an A3000. An A2000 is usually said not to have a bus
   timeout at all. (On a Zorro III backplane the timeout is
   [Super Buster](superbuster.md)'s and the specification requires it.)
4. ~~**The /SLAVEn and XRDY signals.**~~ **Both settled, and the
   answer was in two documents this project already had.**

   **/SLAVEn is Buster's**: pins 12 to 16 of the DIP-48, one per slot,
   non-bussed — which is in the pin table at the top of
   `rtl/buster/buster_pins.sv` and had been since it was read. It is
   implemented now: the core counts them, because counting is the
   point. Super Buster's specification (§6.1.4) says the controller
   raises /BERR if more than one slave answers an address, and a
   controller with a single bussed /SLAVE could not detect that at
   all. Two cards answering is what two cards configured to the same
   address look like, which is a broken autoconfig chain.

   **XRDY is not Buster's, it is GARY's** — U102 pin 31 on the A2000
   Rev 6 schematic, where the slot's pin 18 goes. And it is already
   implemented, in `rtl/gary5719/gary5719.sv`, where `xrdy` is one of
   the terms of `dtack_want`: a card pulls it low and Gary withholds
   the acknowledgement. The Gary Specification's own wording is quoted
   there — "XRDY can only deassert NDTACK, so nonexistent memory
   cannot be made to respond".

   So the question was not open, it was unasked: one signal was in this
   chip's pin table and the other was in another chip's core.
5. **The revisions.** A2000 Busters are usually quoted as revisions 7, 9
   and 11, with 11 the one people fit. What changed between them is not
   recorded anywhere found so far — and since this project is partly
   about *replacing* dead chips, that matters: a replacement has to
   behave like the revision the machine expects.

The honest position is that the arbiter is the chip's job and it is
here, tested; the connector is a pinout problem and it is not.

## Open questions

Beyond the list above:

1. **What Buster does during chip-bus DMA.** Agnus can take the bus
   from the CPU as well, and the two arrangements have to coexist.
2. **Whether a Zorro master can be granted while Agnus has the bus.**
   /BGACK says somebody has it, but Agnus's /DBR is a different signal
   and does not come through here.
3. **Bus-master cycles to chip RAM**, which have to be arbitrated with
   the chipset's own slots. On an A2000 that is Gary and Agnus's
   business, and a Zorro card's access to chip RAM is slow for exactly
   that reason.
