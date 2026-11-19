# Ramsey 390541 — the A3000/A4000 DRAM controller

Status: **done** — core, pads and the pin numbering — 75 checks, 44
mutations, 375 cells / 69 flops. Verified in simulation only.
`rtl/ramsey/ramsey.sv`.

Pads: `rtl/ramsey/ramsey_pins.sv` — the electrical layer **and the pin
numbering**, read off the Amiga 3000 Rev 9 schematic (sheet 18, U890)
with `tools/sym_pins.py` rather than transcribed by eye. See
[pads.md](pads.md).

The memory controller for the 32-bit Amigas: row and column
multiplexing, refresh on a timer, page mode, and the 68030's burst
cycles. Two revisions are usually quoted (rev 4 and rev 7) and they
differ in what memory they accept.

## The registers

| Address | What |
|---|---|
| `$00DE0003` | control: refresh rate, page mode, burst, wrap, RAM width |
| `$00DE0043` | version — `$0D` or `$0F`, and **load-bearing** |

**Both registers are at ODD addresses, and A0 is pin 19 of this part.**
A decode that stopped at A1 would answer for the byte below each of
them, and `$DE0002` is not a spare byte: it is **Fat Gary's hard-rekick
flag** (see [fatgary.md](fatgary.md)). Two chips would drive the bus.
This core did stop at A1 — it took `addr[23:1]` and never had the pin —
and nothing in a register test could see it, because a test that visits
only this chip's own addresses never asks the question. It took wiring
the chip into an emulator next to Fat Gary and asking *which chip
answers `$DE0002`* to find it. The testbench now reads two addresses
that belong to somebody else and requires silence, and two mutations
put the old decode back.

**The version register is load-bearing**: Kickstart reads it to decide
which memory arrangement it is talking to, so a core that returned
something else is a machine with no fast RAM. Both documented values are
parameters.

| Control bit | |
|---|---|
| 0 | **PAGE** — page mode |
| 1 | **BURST** — respond to /CBREQ with 68030 burst cycles |
| 2 | **WRAP** — during a burst, wrap inside the line |
| 3..2 | refresh rate: 154, 238 or 380 cycles, or disabled |
| 4 | RAM width |

## Row and column

**The row is the HIGH address bits** and the column the low ones, and
that way round is the whole reason page mode exists: consecutive
addresses then share a row, so a run of them costs one row time and a
/CAS strobe each. With the halves swapped — which is how this was first
written — every sequential access lands in a different row and page mode
cannot help at all. That is a performance bug nothing else notices.

**/RAS must fall with the row still presented.** A DRAM samples the row
on that edge, so the row has to be stable *across* it; driving the
address and the strobe together is a setup-time violation that simulates
perfectly and fails on a board. The state machine has a state for it,
and so does [Fat Agnus](agnus8367.md#fat-agnus--8370--8371), which had
the identical bug.

**Page mode waits for a NEW request.** Testing the request line at the
end of an access sees the access being acknowledged still asserted and
re-runs it for ever; the page state waits for a fresh one, closes on a
row change, on a refresh, and on a timeout, because DRAM limits how long
/RAS may stay low.

## Burst mode

A 68030 fills its cache a **line** at a time — four long words from one
address with A3 and A2 counting — and asks for it with **/CBREQ**. Memory
that can supply them says so with **/CBACK** and then answers four
times; memory that cannot leaves /CBACK high and the CPU does four
separate reads instead. The protocol is the CPU's (*MC68030 User's
Manual*, "Burst Operation").

Where the speed comes from: the four long words are in the same DRAM
row by construction, so after the first they cost a **/CAS strobe each**
— one row time for four transfers. The testbench checks exactly that:
four acknowledgements, **one** /RAS fall, four /CAS falls, and /RAS low
at every one of them. A core that closed and reopened the row between
transfers has the same number of falling edges and none of the speed,
which is why the last of those checks exists.

**A burst starts at the long word the CPU asked for**, not at the start
of the line: the line is filled beginning with the word that actually
missed.

**A burst is four transfers, whatever WRAP says.** WRAP decides whether
the count comes round *inside* the line, not how long the burst is —
counting only the low address bits and stopping when they reach three
gives a burst that never ends when WRAP is set, which is what the first
version here did.

* **WRAP clear**: a burst starting at long word 2 stops at the line
  boundary — two transfers. That is what a 68030 expects when the line
  it wants straddles a boundary.
* **WRAP set**: the count wraps and all four are supplied.

**The CPU can stop early** by dropping /CBREQ, which it does when it has
what it came for.

**The contract on the memory side**: `mem_req` starts the access and the
burst carries on under /CBREQ, so the requester drops `mem_req` when it
sees the first acknowledgement. Holding it up asks for another burst as
soon as the first finishes — which is right, and is what a testbench
that waits for four acknowledgements with the request still asserted
will see.

## Refresh

Takes priority over an access, because the alternative is losing memory.
The rate comes from the control register (154, 238 or 380 cycles, or
off) and a refresh is a /RAS-only cycle — the DRAM's own counter
supplies the row.

## /STERM, and the cache's hold-off on /WAIT

Both of these are **documented**, in the *A4000/A3000 Hardware Developer
Notes* §11.1, which is the one place this project has found that says
what Ramsey's termination pins do.

**/STERM** is the 68030's *synchronous* termination: data is latched on
the next rising clock edge and the cycle is two clocks rather than
three. It is why motherboard RAM is faster than anything on the
expansion bus, and here it is the pin form of `mem_ack` — one decision,
not two, because a second generator for it would be a copy no mutation
could tell from the original.

**/WAIT** is a local-bus cache's hold-off, and the document is quotable:

> Asserting this signal will disable address decoding of onboard Fast
> RAM by the RAMSEY chip and Zorro II/III bus accesses by the BUSTER
> chip… Assertion of /WAIT will keep /STERM, /CBACK, etc. tristated by
> BUSTER or RAMSEY and may be controlled by the cache control logic.

Two things follow, and each is a check:

* **the decode is disabled, not just the answer.** A core that started
  the access and withheld the acknowledgement would strobe /RAS on a row
  the cache was about to supply from its own copy — and the rerun would
  then find the page open on the wrong row. So `/WAIT` is tested where
  the access *starts*.
* **/CBACK and /STERM are tri-state, not open drain.** This project had
  /CBACK open-drained on the reasoning that more than one memory might
  answer a burst request; "tristated by BUSTER or RAMSEY" settles it,
  and the pad layer now has one enable for the pair, driven by `/WAIT`.

The reason for all of it is a number the same section gives: a 68030
allows **18 ns** to decide a cache hit, which is not enough, so a cache
asserts /STERM before it knows and reruns the cycle with /HALT and /BERR
if it missed. That only works if Ramsey is not also driving the pin.

The scope of /WAIT is the RAM decode. Ramsey's own registers at
`$00DE0003` and `$00DE0043` still answer under it, which is checked —
a cache claiming an address in fast RAM has nothing to say about the
control register.

## What the A3000 schematic settles

The pin table is in the wrapper, extracted from the schematic's symbol
and checked (83 of 84 pins; pin 12 is not drawn, the symbol's left
column running 11, 63, 13). Three of its facts correct this core, and
they are recorded as gaps rather than quietly fixed because each needs a
decision about what the core's interface should be:

* **four /CAS pins and four /RAS pins** — `_CASLL`, `_CASLH`, `_CASHL`,
  `_CASHH` are the four byte lanes of a 32-bit word, and `_RAS0..3` are
  four banks. **Both are implemented now**: the single `ras_n`/`cas_n`
  pair is the *timing* — one sequencer — and the four of each are that
  timing fanned out to the bank the address picks and the lanes the
  access wants, which keeps the decode and the state machine separately
  mutable.

  Two rules in that fan-out are worth knowing. **A refresh reaches every
  bank**, because the DRAM's own counter supplies the row and a refresh
  that strobed one bank would leave three quarters of memory decaying —
  a machine that works for a few seconds after a cold boot and then
  corrupts whatever it is not touching. And **a write strobes only the
  byte lanes the CPU asked for** while a read strobes all four, which is
  what makes a byte write a byte write; the byte enables are a new input
  (`mem_be`), because a controller without them cannot do one at all.
* **ten multiplexed address pins**, MA0-MA9, where this core computes
  eleven — RAMWIDTH's 4M × 4 configuration needs the eleventh. Ten
  addresses the 1M × 4 DRAM an A3000 is fitted with, so the pad layer
  drops the top bit and says where it went.
* **the data connection is D31-D24.** Ramsey's registers are byte-wide,
  and a byte register on a 32-bit bus appears on the top byte — so this
  core's 8-bit port is the *high* byte of the CPU's bus.

It also names five pins this core has no equivalent for: `_PWRUP`,
`RSPEED` (the RAM speed strap, next to the J851 jumper on the same
sheet), `_DMAEN`, `_BUFEN` and `CLK90`, plus FC0-FC2.

## What is not implemented

Nothing in the register set. What is outside it:

**`/DMAEN` (pin 13), the DMA counter.** The *A4000/A3000 Hardware
Developer Notes* §12.8 list it as a local bus slot signal and mark it
**"Reserved"**. What it counts is not stated there or anywhere else
found, so this is a gap blocked on a document rather than work waiting
to be built — and the distinction matters, because the other pins on
this list were the latter and are done.

**`_PWRUP` (15) and FC0-FC2 (16-18).** The function codes would let
this chip see a CPU-space cycle, which it has no register in; `_PWRUP`
is a cold-start indication with no stated effect on anything Ramsey
does. Both are accepted by the package and used by nothing, which is a
statement about the chip rather than an omission.

## What was on this list and is not any more

**`/BUFEN` (pin 1)** — the memory data buffers' enable. On through
every state of a cycle **including a refresh**, which drives the array
even though it drives no data, and off in idle and precharge. Precharge
is the interesting exclusion: it is where the array stops driving, so
buffers held on there would leave the memory's data on the CPU bus
into whatever came next.

**`CLK90` (pin 63)** — CPUCLK a quarter period late, which is the edge
a DRAM controller places its strobes against. And **a mutation found a
design error here**, which is worth the space:

The first version made it from a free-running internal divider, the
same expression as Fat Gary's CCKQ — one counter bit XORed with the one
below. That produces a waveform of exactly the right *rate*, and the
mutation "CLK90 is in phase rather than a quarter late" could not be
caught, because **phase is only meaningful against another signal** and
there was none: the divider's phase relative to the CPU's clock was
whatever reset happened to leave it at.

The whole point of the pin is its relationship to CPUCLK, so CPUCLK —
pin 10, which this core did not take — is what it has to come from.
It does now, as a single flip-flop: the CPU clock is a quarter of the
core clock, so a quarter period is one core clock and the delay is one
register. The testbench compares the two exactly, and a second check
starts CPUCLK in the opposite phase, which a divider would ignore and
a delay cannot.

**`RSPEED` (pin 73)** — the RAM speed strap, the companion to RAMWIDTH;
the A3000's J851 jumper block is on the same schematic sheet. Slow RAM
gets **one extra clock in the row phase**, which is where a slower
array needs it: the row address has to be stable for longer before
`/RAS` falls.

Two things about it are honest rather than tidy. **Which jumper
position means slow is a parameter**, because no document found says —
the default takes the bar in the name at face value. And the testbench
shows the penalty is in the *row phase specifically* by measuring an
access that has no row phase: with page mode on, a second access in
the row already open costs the same whether the strap says fast or
slow. That is a better check than counting a burst, which is what it
replaced after the burst measurement turned out to be timing four
separate accesses rather than one burst of four.
