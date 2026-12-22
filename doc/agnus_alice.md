# Alice 8374 — the AGA Agnus

Status: **done** — core, pads and the pin numbering — 63 checks, 45
mutations, 11940 cells / 1658 flops. Verified in simulation only.
`rtl/agnus8367/agnus_alice.sv` is the tie-off; the behaviour is in the
Agnus chain behind its `AGA` parameter, and the rest of the chip is
[the ECS Agnus](agnus_ecs.md).

Pads: `rtl/agnus8367/agnus_alice_pins.sv` — the electrical layer **and
the pin numbering** (PLCC-84, from the A4000 Rev B schematic). Compare
it with Fat Agnus's: the same pin ring, with /AS and /UDS given up for
A21 and A22 and the second /CAS for a tenth DRAM address — which is what
2 MB of chip RAM costs. See [pads.md](pads.md).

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

## FMODE: the wide fetch

`$1FC`, and it is where AGA's bandwidth comes from. Eight planes at 640
pixels do not fit in a 16-bit fetch per slot, and the slot table has no
room for more slots, so the fetch got wider instead:

| FMODE bits 1..0 | bitplane fetch |
|---|---|
| `00` | 16 bits — one word, as every earlier part |
| `01` | 32 bits |
| `10` | 32 bits (the two codes are one 32-bit fetch) |
| `11` | 64 bits |

**One slot, one plane, two or four words.** The pointer advances by a
word per word fetched, and the words go to BPLxDAT one after another for
Lisa to assemble into a single shifter load — Lisa's shifters are 64
bits wide for exactly this, see
[denise_lisa.md](denise_lisa.md#fmode-the-wide-fetch). Fetching one word
of each plane four times over would move the same amount of data and
show a quarter of each plane four times, so the testbench checks the
*shape*: four consecutive words of one plane, then four of the next.

**A fetch interrupted by the fetch window closing still finishes.** That
is not a nicety: handling the acknowledgement only while the window is
open leaves such a fetch with its word counter frozen, so it never
reaches its last word, the memory stays selected for ever, and the same
BPLxDAT is written thousands of times. That is what happened here, and
the testbench found it by looking at how long each plane's run of writes
was.

**And the SLOTS stretch with the fetch.** This is the half that was
missing, and an emulator found it: the point of a wide fetch is not
more data but *fewer slots*, so a plane needs a slot a quarter as
often and the fetch unit is 16 colour clocks in hires where a 16-bit
fetch wants four. The slot allocator cannot see FMODE, so
`agnus_bpldma.sv` hands it the width and the window's start
(`bpl_words`, `bpl_start`) exactly as it hands it BPU and HIRES. With
the group left at four, an AGA Workbench fetched 128 words a line
where it wanted 44, which is a screen of noise.

Three rules come with it, and all three are what two real screens
expect:

* **The window is counted in units of the fetch**, from DDFSTRT and
  not from the start of the line — Kickstart asks for DDFSTRT `$38`
  with 64-bit fetches, which is not a multiple of sixteen, and a
  pattern aligned to the line would start it eight colour clocks late
  and lose a fetch off the end.
* **DDFSTOP and the hard limit say where a fetch may START**, and one
  that has started runs to the end of its unit. A CD32's animation is
  `$28` to `$D8` with 64-bit fetches and its last unit begins exactly
  ON the hard limit: read as "no fetching past `$D8`" it loses four
  words from three of its eight planes.
* **A DDFSTOP inside a wide unit rounds UP**: the last unit is the
  first one starting at or after DDFSTOP. Galaga AGA's game screen is
  lores, 64-bit, `$38` to `$C8`, six interleaved 40-byte planes (the
  pointers are 40 apart) with a modulo of 192, so a line advances 240
  bytes and the fetch must be 48 bytes, six units. Rounding down gave
  five and the playfield slid 64 pixels a line. minimig's sequencer
  counts six too. On a unit boundary the two rules agree.
* **A wide fetch's planes take CONSECUTIVE colour clocks**, not every
  other one. The even-first order is what keeps a 68000 alive through
  a four-plane lores display and only makes sense for a one-cycle
  fetch; eight planes of 64-bit hires fill their unit, and spread
  every other clock the CD32's last unit would want colour clocks a
  227-clock line has not got.

The counts those produce — **44 words a plane** for the AGA
Workbench's two planes at `$38`–`$D8`, **48** for the CD32's eight at
`$28`–`$D8` — are what each screen's *modulo* expects, which is the
oracle: a guest sets its modulo to make up the difference between
what it expects to be fetched and the stride of its bitmap, so a core
that fetches a different number leaves the pointer in the wrong place
and shifts every line after it.

**What is still 16 bits is the BUS.** A real Alice has a 32-bit chip RAM
bus and does a 64-bit fetch in two accesses; this core's memory
interface is 16 bits, so it takes four. The addresses, the pointer
arithmetic, the words and what Lisa does with them are all the same —
what differs is the cycle count, and the bus width is a property of the
*pins*, which is the layer this project has deferred. A slot therefore
has to be longer here than on the real chip, and `mem_overrun` says so
when it is not. Since the planes of a wide fetch pack into consecutive
colour clocks, four 16-bit cycles will not fit in one of them however
long the clock is made, so the FMODE checks now REPORT the overruns
rather than requiring none: what they check is the shape and the count
of the fetches, which is the allocator's business, and the width is the
pins'.

**BSCAN2** (FMODE bit 14) is implemented with it, and it is the other
half of a scan-doubled display: normally the odd-numbered planes take
BPL1MOD and the even-numbered ones BPL2MOD, and BSCAN2 changes the
question from "which plane?" to "which line?" -- every plane takes
BPL1MOD on one line and BPL2MOD on the next. That is what two
interleaved fields in one bitmap need, where consecutive displayed
lines are a long way apart in memory. The alternation is against the
display window's own parity, so it does not shift when the window
moves. (From minimig's `agnus_bitplanedma.v`, the only place it is
written down.)

**On a six-plane part none of this exists.** The register is not written
and the word count is forced to one, which the Fat Agnus suite checks
from the other side — a core that widened the fetch anyway would write
BPLxDAT four times per plane and Denise's 16-bit shifter would show the
last of the four, throwing away three quarters of the picture.

## The hard stop at $D8, measured on a real A4000

The fetch window's hard limits are colour clocks `$18` and `$D8`
([agnus_ecs.md](agnus_ecs.md), "HARDDIS"). On 22 Dec 2026 Daniel's
A4000 (Alice `$33` NTSC, Lisa) was asked what it does with a DDFSTOP
past `$D8`: acct `linux/ddfprobe` under Linux, BEAMCON0 0, DDFSTRT
`$38`, one plane, readings in acct
`readings/a4000-ntsc-lisa-tf4060-linux-ddfprobe-20261222.log`. Words a
plane a line:

| mode       | `$D0` | `$D8` | `$DA`..`$DE` | `$E0`    | `$E8` |
| ---------- | ----- | ----- | ------------ | -------- | ----- |
| lores      | 20    | 21    | -            | 21       | 25    |
| hires      | -     | 42    | -            | 42       | 50    |
| shres FM 0 | 80    | 84    | no count     | no count | -     |
| shres FM 1 | -     | 84    | -            | no count | -     |
| shres FM 3 | -     | 84    | -            | no count | -     |

Two rules follow, and `agnus_bpldma.sv` has both, on an eight-plane
(AGA) build only:

* **Super-hires is not clamped at `$D8`.** Lores and hires at `$E0`
  fetch exactly what `$D8` does; super-hires at `$DA`..`$E0`, in FMODE
  0, 1 and 3, does not give the `$D8` picture, which a clamp would.
  WinUAE has this (`check_harddis`: SHRES or UHRES opens the horizontal
  limits); minimig, which this core followed until now, does not. How
  far the fetch then runs could not be counted on the machine (the
  picture after the first line was disturbed, most likely by the fetch
  running into the next line); here the window stays open to DDFSTOP's
  own rule or the end of the line. In FMODE 1 and 3 the unit after
  `$D8`'s starts at `$E0` and its plane-1 slot is past the end of a
  227-clock line, so in this model only FMODE 0 fetches more words.
* **DDFSTRT and DDFSTOP set and clear a flip-flop that a line end does
  not reset.** With DDFSTOP `$E8`, which no line reaches, the flop is
  still set when the next line begins, so the fetch starts at the hard
  start `$18`: 25 lores and 50 hires words are exactly the units
  `$18`..`$D8`, and the probe's first window line started four lores
  words early too. The hard stop still ends the line: a unit after
  `$D8`'s would have its plane-1 slot past the line's end in both
  modes, so the count cannot tell, and WinUAE (whose ECS/AGA sequencer
  is this flop, `ddf_enable_on`) says the stop acts.

**Still unverified, kept as they were:** whether SHRES opens the hard
*start* too (WinUAE: yes); UHRES (WinUAE counts it; not modelled);
VARVBEN, which this core counts in the horizontal term with minimig and
WinUAE counts only in the vertical one; a DDFSTOP before DDFSTRT, where
the flop would also carry (WinUAE then fetches from `$18` to the stop
and from the start to `$D8`; this core fetches nothing, as
before); how far a super-hires fetch past `$D8` runs, and whether it
carries over the line end; and every ECS and OCS part, which was not
measured and is unchanged. `tb_agnus_bpldma_aga.cpp` checks the window
colour clock by colour clock, `tb_agnus_alice.cpp` counts the words
through the whole chip, and `tb_agnus_bpldma.cpp` that a six-plane
build is unchanged.

## WIDE_MEM: a wide fetch in one slot, on a memory that can

On a 16-bit DRAM bus a 64-bit fetch is four memory cycles, and with
`agnus_fat.sv`'s controller even paged they take more than the eight
master clocks of a colour clock: the next grant arrives while the memory
is still answering. `WIDE_MEM = 1` is for a memory that can hand over the
whole aligned 64-bit block a word is in (block RAM on an FPGA, as the
smol68k A4000 build has): the first word of a fetch is an ordinary cycle,
with the row put on the pins in `D_IDLE`, and each further word Agnus asks
for (`mem_more` from `agnus8367.sv`, the bitplane or sprite client saying
it wants the next word at once) is answered on the next clock from the
latched block -- four words in clocks 4..7 of the slot. A burst never
wraps its block; a fetch that runs past the end carries on with an
ordinary cycle. `tb/tb_agnus_alice_wide.cpp` checks every width, an AGA
Workbench screen and a CD32 eight-plane screen at eight clocks a slot:
no overruns, and every word the memory's own. Default 0: the chip as it
is.

A gap the wide sprite test found, since fixed (e408aac): `agnus_sprdma`
fetched a wide sprite's POS and CTL a word each, where an AGA wide sprite
takes a whole fetch unit for each, so its data pointer was not aligned to
the fetch width. Every fetch is now as wide as FMODE says, control words
included; see the FMODE notes above and `agnus_sprdma.sv`.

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

1. ~~**Whether Alice's sprite fetches widen with FMODE too.**~~
   **Implemented.** FMODE bits 3..2 are the sprite fetch width and they
   work exactly as bits 1..0 do for a bitplane: a sprite is still
   sixteen sprite-pixels wide, but at the super-hires pixel rate each
   one is a quarter the width, so covering the same screen distance
   takes two or four times the data.

   Both halves of the chip are involved and the split is the same as
   the bitplanes': `agnus_bpldma.sv` decodes the field (`spr_words`),
   `agnus_sprdma.sv` counts the words of the current fetch off and
   raises `dma_more` while there are more to come, and `agnus8367.sv`
   holds the granted slot's selection until the last of them -- the
   extra words belong to the slot that was granted, not to whoever
   would have had the next one. Lisa assembles them: see
   [denise_lisa.md](denise_lisa.md).

   **The control words are fetched as wide as the data.** SPRxPOS and
   SPRxCTL are 16-bit registers, so each takes the FIRST word of its
   fetch and the rest are padding, but the pointer moves a whole fetch:
   a 64-bit sprite's list is POS,0,0,0,CTL,0,0,0 and then the data.
   minimig's pointer arithmetic says so (its sprite pointer advances by
   the FMODE width on every fetch, control words included). Fetched one
   word each, as this core first did, a wide sprite takes CTL from a
   padding word and its data from the middle of its list -- the suspect
   for Galaga AGA's garbled game screen on the A4000 card.
   `agnus_sprdma.sv` loads `words_wide` for every
   fetch and writes a control register only from the first word of
   one; `tb_agnus_sprdma.cpp` checks which word each register takes at
   two and four words a fetch, and `tb_agnus_alice_wide.cpp` starts a
   list half way into a 64-bit block so that every fetch crosses one.

   Measured, not reasoned about: `tb_agnus_alice.cpp` counts the writes
   to SPR0DATA and SPR0DATB over a frame -- 19 words with FMODE 0, 38
   with a 32-bit fetch, 76 with a 64-bit one -- and checks that setting
   the **bitplane** field leaves the sprites at 19.
2. ~~**BPAGEM** (FMODE bit 15): chip RAM page mode.~~ **Implemented.**
   `agnus_bpldma.sv` decodes the bit, `agnus8367.sv` resolves it
   against *which client* was granted the slot — a copper MOVE or a
   blitter word is one word at a time and gets no page mode, because
   neither has a row to keep open — and the DRAM controller in
   `agnus_fat.sv` acts on it: in the precharge state, if page mode is
   allowed **and the next address is in the row already open**, /RAS
   stays low and the cycle goes straight to the next column. Three
   states saved out of six.

   The row comparison is not decoration. Strobing a column against the
   wrong open row reads the wrong word silently, and only when a fetch
   straddles a row boundary — which is the kind of fault that looks
   like a corrupt sprite once a screen.

   The testbench measures it the one way that cannot be faked: it
   counts /RAS falls against /CAS falls over the same display. One
   column strobe per word either way; with page mode the row strobes
   collapse, and **the planes written are identical**, because page
   mode is a timing optimisation and must not change what is read.

   **And the testbench found a real bug in the first version**, which
   is the clearest argument for measuring rather than reasoning. The
   controller decided about paging in its precharge state — one cycle
   after /CAS — where the request that had just been satisfied is
   *still asserted*, because a client drops its request the cycle
   after its acknowledgement. So it paged a fifth column strobe to the
   same column of every four-word fetch. The count gave it away at
   once: 4640 column strobes where 3712 words were fetched, the
   difference being exactly the number of fetches.

   The fix was structural, not a patch: hold the row through the idle
   state and decide a cycle later, when the next request is real. That
   is also what a real controller does — a row stays open until
   something wants a different one — so the state machine now has a
   `D_HELD` state where /RAS is low and nothing is being strobed.

   It follows that the saving is a **within-fetch** one: 3712 words in
   928 row strobes, exactly four to one. A single-word fetch saves
   nothing, and the row does not survive to the next bitplane slot
   either, because refresh and the CPU take slots in between and
   neither may page, so each closes the row on its way through. That is
   all page mode claims to be, and it is what makes a 64-bit fetch fit
   where a 16-bit one used to.
3. **The 32-bit bus.** The core's memory interface is 16 bits, so a
   64-bit fetch is four accesses where the real part needs two. Page
   mode is what makes the four affordable; the bus width is a property
   of the pins, and the pin table is there.
4. **Whether the AGA identification differs between Alice revisions.**
   `$22` is what minimig uses and what WinUAE ORs in.
5. **The CD32's Alice**, which is the same part as far as anything here
   knows.
