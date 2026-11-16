# Alice 8374 — the AGA Agnus

Status: **done** — 30 checks, 17 mutations. Verified in simulation only.
`rtl/agnus8367/agnus_alice.sv` is the tie-off; the behaviour is in the
Agnus chain behind its `AGA` parameter, and the rest of the chip is
[the ECS Agnus](agnus_ecs.md).

Agnus again, with eight bitplanes instead of six and a chip RAM bus
twice as wide. In the A1200, the A4000 and the CD32; the half of AGA
that fetches, where [Lisa](denise_lisa.md) is the half that displays.

## Eight bitplanes, and where the fourth BPU bit lives

**BPLCON0 bit 4.** Not next to the other three — by the time eight
planes were added, bits 11..8 were taken — so BPU is bits 14..12 *plus*
bit 4, and a core that reads bits 15..12 as the whole field sees "eight
planes" as zero and fetches nothing at all.

With them come **two more bitplane pointers**, at `$0F8` and `$0FC`, and
the modulo has to reach them: a core whose loop still stops at six
leaves planes 7 and 8 where the other six have moved on from, and the
top two bitplanes of the picture smear sideways, worse further down the
screen.

**BPL1DAT is still written last** in each pass, because Lisa loads every
shifter when it is written. With eight planes there is twice as much
riding on it.

## The identification

VPOSR bits 14..8 read **`$22`** on Alice: the ECS bit (13) and the AGA
bits (9). ECS software sees the ECS bit and is happy; AGA software looks
for bit 9. Kickstart's graphics library asks before it offers the AGA
modes.

## What is not here: FMODE

`$1FC`, the wide fetch, and it is the big one.

A real Alice reads **32 or 64 bits** of bitplane data in one memory
cycle on a 32-bit chip RAM bus, which is where AGA's bandwidth comes
from — eight planes at 640 pixels do not fit in 16-bit fetches. This
core keeps the 16-bit bus of every earlier part, so **FMODE is stored
and read back and nothing acts on it**: the machine behaves as though
FMODE were zero.

That is a recorded gap and not a disguised one — the testbench checks
that FMODE reads back *and* that the fetch is unchanged by it, so the
gap is pinned rather than left to be discovered. Doing it properly means
two things, and they are the next piece of work on this chip:

* a **32-bit memory interface** here, with the DRAM controller fetching
  a longword per cycle;
* **64-bit shifters in Lisa**, because the data has to arrive
  somewhere.

What this core does get right is every address Alice generates in FMODE
0 — which is also the mode an AGA machine uses for a plain 320-pixel
screen.

## The defect this chip's testbench found

Worth recording because it had been sitting in Fat Agnus and the ECS
Agnus, passing every check either of them had:

**Fat Agnus fetched bitplane data for a whole frame and wrote not one
word of it to Denise.**

The reason is a two-moment problem. The slot allocator *grants* a slot;
the memory *finishes* the cycle. With a memory that answers in the same
cycle — which is what a memory controller in an FPGA does, and what
`agnus8367`'s own testbench provides — those are the same moment and
everything works. Put a real DRAM controller underneath, as Fat Agnus
has, and the answer comes several clocks later: the grant pulse is long
gone, and a client that captured its data at the grant captured nothing.

So the grant is now **latched**, the address stays presented until the
memory answers, and each client's acknowledgement is its latched grant
AND the memory's answer. With a zero-latency memory that collapses to
exactly what it was before, which is why every earlier testbench still
passes unaltered.

It was found by counting the BPLxDAT writes, which nothing before this
testbench had done. A check that the data *arrives* is worth more than
any number of checks that the addresses are right.

**And a slot must be longer than a memory cycle.** On hardware it is —
280 ns against a DRAM access — so this cannot happen on a real machine;
in a simulation whose colour clock is faster than its memory it loses a
fetch, silently. There is now a `mem_overrun` output that says when it
has happened, the Fat Agnus family's testbenches check it stays clear,
and one of them provokes it deliberately to prove the report works.

## Open questions

1. **FMODE**, as above.
2. **Whether Alice's sprite fetches widen with FMODE too.** FMODE bits
   3..2 are the sprite fetch mode, and the same gap covers them.
3. **BPAGEM and BSCAN2** (FMODE bits 15 and 14): chip RAM page mode and
   the scan-doubled modulo arrangement. Stored, not acted on.
4. **Whether the AGA identification differs between Alice revisions.**
   `$22` is what minimig uses and what WinUAE ORs in.
5. **The CD32's Alice**, which is the same part as far as anything here
   knows.
