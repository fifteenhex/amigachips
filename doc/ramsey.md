# Ramsey 390541 — the A3000/A4000 DRAM controller

Status: **core and pads** — 54 checks, 29 mutations. Verified in simulation only.
`rtl/ramsey/ramsey.sv`.

Pads: `rtl/ramsey/ramsey_pins.sv` — the electrical layer; the pin numbering
is absent. See [pads.md](pads.md).

The memory controller for the 32-bit Amigas: row and column
multiplexing, refresh on a timer, page mode, and the 68030's burst
cycles. Two revisions are usually quoted (rev 4 and rev 7) and they
differ in what memory they accept.

## The registers

| Address | What |
|---|---|
| `$00DE0003` | control: refresh rate, page mode, burst, wrap, RAM width |
| `$00DE0043` | version — `$0D` or `$0F`, and **load-bearing** |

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

## What is not implemented

Nothing in the register set. What is outside it:

**The pad layer's pin numbering**, as for every chip here but two.

## Open questions

1. **Which revision is which.** Rev 4 and rev 7 are both quoted with
   version `$0D` and `$0F`; which value goes with which revision, and
   what else changed, needs a board.
2. **The refresh rates' exact units.** 154, 238 and 380 are the figures
   usually quoted; whether they are in CPU clocks or bus cycles is not
   settled here.
3. **Whether /CBACK may be asserted before the memory knows the row is
   open.** This core answers on the strength of the mode bit alone,
   which is what the CPU's protocol allows but may not be what the chip
   does.
