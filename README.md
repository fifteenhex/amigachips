# amigachips

Recreations of the Amiga custom chips in SystemVerilog, each one usable
two ways: as a block in an FPGA design, and as a **pin-compatible
replacement for the real part** in a real Amiga.

The second half is the point. There are good open Amiga cores already —
minimig and its descendants boot a whole machine on an FPGA, and they
are where a lot of the behaviour in here was cross-checked from. But a
whole-machine core and a replacement chip are different problems. A core
can talk to its CIA with a chip-select and a write strobe; a replacement
has to answer a 6800-style synchronous cycle on the 68000's E clock. A
core can drive every pin push/pull; a replacement that does will fight
the Amiga's pullups and the other CIA's wired-OR interrupt line. A core
is signed off when the machine boots; a replacement has to behave as the
die behaves, including the parts no software has exercised yet.

So each chip here is built as two layers — a tested synchronous core,
and a thin pad wrapper carrying the bidirectional pads and the real
per-pin drive types — and each one gets a testbench that can fail.

## Current state

**Twenty-one chips, OCS through AGA, each with a core and a pad layer.**
The core comes with a self-checking testbench and a mutation suite in
which every known bug is put back and has to make the testbench fail.
The pad layer carries the bidirectional pads, the drive type of every
shared line — open drain, tri-state or push-pull — and the bus protocol
at the pins; it is linted as a top module, which is all the cover a
tristate can honestly be given. See **[doc/pads.md](doc/pads.md)**.

**All of them have the pin numbering as well**: the CIA and Gary from
their own datasheets; Agnus, Denise, Super Denise and Paula from the
*Amiga Hardware Reference Manual*'s Appendix J, "Custom Chip Pin
Allocation List"; Fat Agnus, the ECS Agnus, Ramsey, Amber, the DMAC,
Super Buster and Fat Gary from the Amiga 3000 Rev 9 schematic; Alice,
Lisa and Bridgette from the Amiga 4000 Rev B one; Buster from the
A2000's; Gayle and Budgie from the A1200's; Akiko from the CD32's; and
the keyboard MCU from the 6500/1 datasheet. Each of those wrappers
carries the table pin by pin, with the mapping to its own ports — and
where a document is itself incomplete, the wrapper says where rather
than filling the gap in by inference. Fat Agnus has two sources that
**disagree** in three places, and all three are recorded rather than
resolved.

The pin tables are **extracted, not transcribed**: `tools/sym_pins.py`
reads a symbol off a schematic page and reports which pins it could not
find, because a table typed out by hand cannot be checked and a wrong
pin number is the one mistake here that destroys hardware.

**Every chip in the list has a pin table**, down to the keyboard MCU —
whose package comes from the 6500/1 datasheet, the 6570-036 being the
same die with different mask-programmed firmware. Seventeen are
complete, every pin of the package present exactly once; four have
every signal pin and not the supply positions, which their symbols do
not draw. A chip is only *done* in this project's own terms when it has
all three deliverables — see
[the deliverables](doc/roadmap.md#the-two-deliverables-and-what-each-chip-has)
— and by that definition **all 21 are done**.

Done is not the same as complete, and this project keeps two different
kinds of "not complete" apart:

* a **gap** is behaviour the real chip has and this one does not. It is
  closed by writing RTL.
* an **unverified** fact is behaviour that *is* modelled where no
  document says whether the model is right — which way a pin points,
  which clock edge a strobe is against. It is closed by a scope, a
  board or a document, and no amount of RTL settles it.

Conflating them makes a claim dishonest in both directions. Each chip's
doc lists both; [the roadmap](doc/roadmap.md) has the gaps in a column.

Completing the last three pin tables turned up three large gaps, and
all three are **closed**, with eight new blocks between them:

| | What the pins said was missing | Now |
|---|---|---|
| **Bridgette** | the real 8242 is a three-bus latching switch, not the strobe generator modelled here | `bridgette_8242.sv` |
| **Budgie** | it is the A1200's 32-to-16 bridge *and* its clock generator | `budgie_xbus.sv`, `budgie_clocks.sv` |
| **Akiko** | it is most of a CD32: the chip RAM controller, the address decode, the whole I/O — **and the CD interface** | `akiko_mem.sv`, `akiko_io.sv`, `akiko_decode.sv`, `akiko_cd.sv`, `akiko_i2s.sv` |

**Akiko's CD interface is modelled now**, which it was not for a long
time because "no public specification" was being used to excuse not
modelling the *interface* when what is unpublished is the *register
map*. Seven pins on a sheet titled SUBCODE/COMMAND I/F: a clock, one
data wire and a direction cannot be anything but a shift register, and
subcode and I²S are specified by the drive and the DAC rather than by
Commodore. So the engines are there and every offset is a parameter.

**What is left in the gaps column** is three kinds of thing, and they
are worth keeping apart because only the first of them is work:

* **Work not done**, with no document missing: **nothing is left in
  this category.** The last entry, `DISPLAYDUAL`, moved to the one
  below when it turned out that UHRES's register *addresses* are all
  that is known about it — minimig, which implements everything else in
  this chipset, decodes the enable bit into a wire and stops there.
* **Blocked on a document that does not exist**: the *addresses* in
  Akiko's CD register map; the *bit positions* of Super Denise's
  ZDCTL/ZDBPSEL; Ramsey's `/DMAEN`, which the Developer Notes mark
  "Reserved"; the DMAC's `IO_DX`; Amber's `FIELD0-2`; what BEAMCON0's
  `CSCBEN` and `BLANKEN` put on the /CSY pin; what UHRES and
  `DISPLAYDUAL` actually do; and which port
  bits of the keyboard MCU carry KCLK and KDAT (that one is in the mask
  ROM). Four of these moved here from the list above when the claim
  they rested on turned out to have no source — which is a result, not
  a retreat: a guess baked into RTL is worse than a gap.
* **Not gaps at all but unverified facts**, which the roadmap keeps in
  a separate category — a pin's direction, a clock edge, a window's
  position in colour clocks. No amount of RTL settles those; they need
  a scope.

Four entries were closed in the last round by asking a document a
question nobody had asked, which is the method this project keeps
rediscovering: Buster's `/SLAVEn` was in its own pin table and `XRDY`
turned out to be *Gary's* pin, already implemented; Lisa's `/BURST` is
the **colour** burst and its `MDAT`/`/MLD` are a serial read of the
board's option straps through a 74HCT166; Alice's `BPAGEM` is chip RAM
page mode; and Paula's write precompensation was excused as "analogue"
when a fast core clock expresses it perfectly well.

A later round found something different and worse: **a defect nothing
could have failed on.** The two display windows are in *different
units* — DIWSTRT/DIWSTOP's horizontal fields in lores pixels,
DDFSTRT/DDFSTOP in colour clocks, two lores pixels each — and this
project compared both against a colour-clock counter, so every display
sat twice as far right as it belongs with the right-hand third off the
end of the line, and every sprite at twice its programmed position. The
standard register values are the proof: `$81`..`$1C1` is 320 lores
pixels, the standard display width, and `$38`..`$D0` is 152 colour
clocks, which at 8 clocks a lores word is the 20 words that fill it. No
test that compares addresses or counts words can see it; only one that
names positions. See
[doc/agnus8367.md](doc/agnus8367.md#the-two-windows-are-in-different-units).

**Nothing here is validated against hardware.** Every figure is from
simulation. That is the largest gap in the project and the only one no
amount of RTL can close.

**But TWENTY-NINE of these blocks and chips are now driven by software
that did not
come from this project.** `rtlbridge/` builds them, verilated, as one
static library with a plain C header each, and a local qemu-amiga tree
calls it from its devices — so in those emulated Amigas:

* both CIAs are `rtl/cia8520/cia8520.sv`, clocked at PHI2, pin by pin;
* the keyboard is `rtl/kbd6570/kbd6570.sv`, talking to CIA-A over the
  real KCLK/KDAT handshake rather than a shortcut;
* every interrupt in the machine goes through
  `rtl/paula8364/paula_int.sv`, including both CIAs' own;
* POTGO, POTGOR and the extra mouse buttons are
  `rtl/paula8364/paula_pots.sv`;
* **every floppy transfer** is `rtl/paula8364/paula_floppy.sv` — the
  raw bit stream going past the head, the sync word found bit by bit,
  the DSKLEN interlock;
* **the serial port** is `rtl/paula8364/paula_uart.sv`, a bit at a
  time at the rate SERPER asks for;
* **every area blit** is `rtl/agnus8367/agnus_blitter.sv`, which is
  every window border and every icon on a Workbench screen;
* **the display list** is `rtl/agnus8367/agnus_copper.sv`, walked a
  frame of beam positions at a time, with the real WAIT comparison;
* **the four audio channels** are `rtl/paula8364/paula_audio.sv`, and
  the CD32's boot chime comes out of them;
* **every bitplane word on the screen** is fetched by
  `rtl/agnus8367/agnus_bpldma.sv`, in the slots
  `rtl/agnus8367/agnus_dma.sv` grants it — the pointers, the modulos,
  the two windows and the plane order, for every line of every frame;
* **every sprite** is `rtl/agnus8367/agnus_sprdma.sv` with
  `agnus_ptrdma.sv` under it: the chip walks each sprite's list,
  compares the line against VSTART and VSTOP and writes SPRxPOS,
  SPRxCTL, SPRxDATA and SPRxDATB into Denise, which is where
  Workbench's mouse pointer now comes from;
* **every pixel's colour index** is
  `rtl/denise8362/denise_bitplanes.sv` -- the shifters, BPLCON1's
  scroll and the dual-playfield split, which an emulator that pulls
  the bits out of the fetched words itself cannot do;
* **the mouse is counted by `rtl/denise8362/denise_mouse.sv`**, which
  is a quadrature decoder and not a pair of registers -- a real mouse
  has no counter in it, it closes two switches a quarter-cycle apart,
  and that is why a joystick works on the same pins;
* **collisions are `rtl/denise8362/denise_collision.sv`**, which the
  emulator did not have at all: CLXDAT, cleared by reading, fed the
  pixels only while software is looking at it;
* **every sprite pixel** is `rtl/denise8362/denise_sprites.sv` with
  `denise_priority.sv` behind it -- the shift registers, ATTACH, the
  AGA widths, and BPLCON2 deciding whether a sprite is in front of
  the playfield, which this emulator used to assume it always was;
* **every colour on the screen** is
  `rtl/denise8362/denise_colortable.sv` — the 256 registers, the LOCT
  half-writes, the bank, extra half-brite and hold-and-modify;
* on an A3000 the picture reaches the monitor through
  `rtl/amber/amber.sv`, the line doubler, as it does on the real
  machine;
* **where the beam is** is `rtl/agnus8367/agnus_beam.sv` -- VPOSR and
  VHPOSR are the counters' own answer, clocked a colour clock at a
  time -- and it is built TWICE, OCS and ECS, so a machine with a
  Fatter Agnus or an Alice has BEAMCON0 and the programmable beam and
  one with an OCS part has not got them at all;
* on an A600 or A1200, the IDE decode, the interrupt latch and the
  serially read ID are `rtl/gayle/gayle.sv`;
* on an A3000 or A4000, the `$DE0000` page is
  `rtl/fatgary/fatgary.sv` and `rtl/ramsey/ramsey.sv`, both together,
  because they share it;
* the A3000's SCSI DMA is `rtl/dmac/dmac_a3000.sv`, and the SAME
  CHIP built as the A590/A2091 part is a Zorro II SCSI card an A2000
  can be given -- it autoconfigures itself into the expansion chain,
  Kickstart puts it at `$E90000` and the chip answers its own
  register map there;
* **the Zorro bus has its controller**: `rtl/buster/buster.sv` on a
  Zorro II machine and `rtl/superbuster/superbuster.sv` on a Zorro
  III one, asked the question only it can answer -- how many cards
  are answering this address, since it has each slot's /SLAVEn
  separately and two at once is a bus collision;
* **the A3000's $DE0000 page crosses `rtl/bridgette/bridgette_8242.sv`**
  in both directions, which is the bus those registers are really
  on: a transceiver has no registers of its own, so the only honest
  use for it is to carry something, and now it does;
* on a CD32, the identification register, the chunky-to-planar port
  and the NVRAM's two wires are `rtl/akiko/akiko.sv`;
* and on an A500 or A2000 the ROM overlay is decided by
  `rtl/gary5719/gary5719.sv`, which is also asked whether the
  emulator's memory map is the one it decodes — the A1200 asks
  `rtl/budgie/budgie.sv` the same question, because that is its job
  there.

* **The Picasso IV** (`rtl/picasso4/`, [doc/picasso4.md](doc/picasso4.md))
  is the second Zorro card here, and the first built around a catalogue
  chip from retrochips: Village Tronic's Zorro III RTG board around the
  Cirrus Logic CL-GD5446 (`retrochips/rtl/gd5446`, a submodule). The
  board's own logic -- AutoConfig, the windows at +600000h (I/O) and
  +1000000h (frame buffer), the byte-lane rules, the bank byte, the
  flash, the flicker-fixer bytes -- is this repository's; the chip is
  not. qemu-amiga's `-device picasso4` drives it.

Kickstart 3.1 boots on an A500, A500+, A600, A1200, A2000, A3000 and
A4000, and the CD32 reaches its animation — which is a copper-driven
display with a chime under it, so that screen alone is three of these
chips at once. **Workbench 3.1 boots three
ways**: from floppy, from an IDE disk on an A1200 through Gayle, and
from a SCSI disk on an A3000 with every byte crossing the Super DMAC's
FIFO. Right-Amiga+E opens the Execute requester, which is the
keyboard's shift register and its acknowledge handshake end to end;
holding the right mouse button pulls down the menu bar, which is
Intuition polling POTGOR every frame; and a character poked straight
into SERPER and SERDAT comes out of the host's serial log.

**And four of them answer "that would be too slow" with a number.** The
copper, the audio and the bitplane fetch run on a free clock rather
than on bus cycles,
and their bridge tests print what they cost: **3.7 ms a frame** for
the copper (18% of a core at 50 Hz) and **580 ms a second** for four
channels at the fastest period the hardware allows (58% of a core, and
nothing at all while the machine is silent), and **0.3 ms a frame** for
the colour table read out once a line — against 7.7 ms for a frame of
HAM taken pixel by pixel, which is what hold-and-modify costs and only
on a HAM screen, and **11.3 ms a frame** for three planes of
bitplane DMA, which is 57% of a core and the price of fetching a
screen one colour clock at a time. The copper and the audio are half
what they first measured, and the halving came from reading what the enable
actually is in each case — a copper WAIT can only land on an even
colour clock, and the audio block uses `cck` as a level and never as
an edge, so it can be held high.

That is not hardware, and a testbench this project wrote is still what
says a chip is *right*. What it adds is a witness with no stake in the
misunderstanding: Kickstart was written against the real parts, and it
does not care what this repo believes.

**And it has already found EIGHTEEN faults no testbench here could
have.** Four of them are the kind a single chip can hide:

* Akiko's identification register was `$C0FFEE00`; CD32 Kickstart
  compares the second word with `$CAFE`, so it is `$C0CACAFE` — and
  this core made a CD32 detect itself as an A1200.
* That port's NVRAM lines are **two** registers, data and direction.
* The keyboard MCU began its next byte while the machine still held
  KDAT low — a race no testbench here noticed, because every one of
  them released the line the moment it had taken the byte.
* The keyboard MCU answered a missed handshake with `$F9` and stopped
  there, where the HRM has it resync with single 1 bits, send `$F9`
  and then **the same code again** -- and send nothing at power-up
  until a 1 bit is answered. A lost code that is a key RELEASE is a
  key AmigaOS repeats until another is pressed; the emulator's trace
  showed the code going missing, and its boot showed `$F9 $FE` where
  `$FD $FE` belongs once the host stopped acknowledging for it.

Two are about chips that SHARE something, which a per-chip testbench
cannot ask about at all:

* **Ramsey answered Fat Gary's `$DE0002`**: both its registers are at
  odd addresses and its core took `addr[23:1]`, so it decoded the byte
  below each of them — including the A3000's hard-rekick flag, which
  is Gary's. A0 is pin 19 in Ramsey's own pin table.
* **Fat Gary could not say when it was answering**, so its pad layer
  drove its one data pin for every read in the `$DE` page, Ramsey's
  registers included.

Two are register maps that were **transcribed instead of counted**,
and both had testbenches bound to the same wrong addresses, so they
agreed:

* nine of the Super DMAC's eleven A3000 offsets — ISTR at `$10` where
  it is `$1E`, CNTR at `$06` where it is `$0A`, and so on down;
* and the blitter's three data registers, which run **C, B, A** at
  `$070`, `$072`, `$074` and were B, A, C. Every blit that takes a
  channel from its register rather than from memory used somebody
  else's value, and that includes the commonest blit on an Amiga.

One is a mode that only exists in a build the tests never made:

* **extra half-brite looked up the wrong register on AGA.** Index bit
  5 means "half brightness" and is not part of the register number;
  the AGA colour table reaches all 256 registers, so keeping it landed
  32 registers further up. On OCS the table is 32 entries and the mask
  happens by itself, which is why the block's own testbench — which
  builds the OCS part — could not see it.

One is a pin table nobody asked the right question of:

* the A3000 DMAC decoded the WD33C93's two registers **exactly**,
  where that package has no A1 at all: it selects the SCSI chip for a
  whole window and the board wires A1 to its register select.
  `scsi.device` writes SASR at `$49`, so the machine hung at a black
  screen waiting for an interrupt it could not acknowledge.

And four are Paula's disk block, which is the most-used path in the
machine:

* **a sync word inside the data was never stored** — storing and
  syncing were one branch — and every AmigaDOS sector begins with the
  sync word *twice*, so every sector arrived a word short of where
  `trackdisk.device` expects it;
* and the write path was a word late and a word short, and lost a bit
  off the front of the first word whenever Agnus answered late in a
  cell: three faults, fixed by priming the block, counting words put
  on the wire rather than words fetched, and starting the cell with
  the data.

And three are the display fetch, where the testbench and the core
agreed with each other and Workbench did not:

* **the slot allocator granted the bitplanes every even colour
  clock.** A plane gets ONE slot in a word period at a fixed rank —
  even clocks first, odd ones only past half the planes — so a
  one-plane screen was fetching four words where it needed one. That
  is also the mechanism behind "six planes halve the 68000", which
  the core could not have reproduced.
* **the fetch window shut a group early, and hires needs a group
  more than the arithmetic suggests.** DDFSTOP names a colour clock
  but the fetch stops at the end of that clock's word period, and the
  hires count is `(DDFSTOP - DDFSTRT) / 4 + 2`, not `+ 1`: the
  standard 640-pixel screen is 42 words a plane and the core fetched
  41. A word short on every line, with the pointer left where the
  fetch stopped, shears the picture one word further right on each
  scanline down the screen.
* **the request was a clock behind its window.** It was registered,
  the window opens on a group boundary and the slots are aligned to
  the same boundary, so the first group of every line was missed —
  nineteen words where a screen fetches twenty, for ever.

The last two are the clearest example in this project of a fault no
self-checking testbench could reach: both testbenches were asking
whether the window ended where the core said it ended.

And one is AGA's wide fetch, which the same wiring exposed a day
later:

* **the slot allocator did not know how wide a fetch was.** FMODE
  makes a bitplane fetch two or four words, and the point of it is
  FEWER SLOTS, not more data — a 64-bit fetch covers four word
  periods of screen, so a plane needs a slot a quarter as often. With
  the group left at one word an AGA Workbench fetched 128 words a
  line where it wanted 44. Closing it needed three rules, and each
  was settled by what a real screen's MODULO expects: the window is
  counted in units of the fetch and from DDFSTRT rather than from the
  start of the line; DDFSTOP and the hard limit bound where a fetch
  may START, not where it must stop; and the planes of a wide fetch
  take consecutive colour clocks, because eight planes of 64-bit
  hires otherwise want colour clocks a 227-clock line has not got.
  Two screens agree with the result and disagreed with everything
  else tried: an AGA Workbench at 44 words a plane and a CD32's
  animation at 48.

The **Zorro II and III slot** is fully known as well — all 100 pins in
all four bus modes, and the four drive groups, from the *Zorro III Bus
Specification* — so a backplane can be built even where the controller
chip's own package cannot be matched. See [doc/zorro.md](doc/zorro.md).

Building the pad layers changed three cores, which is the sort of thing
a pad layer is for. Agnus, Denise and Paula each gained a **`dout_oe`**
— "this chip is answering" — because the chip bus cannot be driven from
the read value: DMACONR reads zero with DMA off, CLXDAT reads zero when
nothing collided, and VPOSR reads zero through the top field of a short
frame, and all three are indistinguishable from "not my register". A
core that drove the bus whenever its read value was non-zero would have
worked in every simulation and fought the rest of the chipset in the
machine. Each of those three now sweeps all 256 register addresses
against the Hardware Reference Manual's list of readable registers, in
both directions.

**And three of them are WHOLE CHIPS rather than blocks**, which is
the same RTL cut at a different place: `amigachips_agnus.h`,
`amigachips_denise.h` and `amigachips_paula.h` take the chip and give
a host its PINS -- a register bus, the DRAM strobes, the RGA bus --
where the others take a block and give it a transaction. Agnus comes
in all three parts (a Fat, a Fatter and an Alice) and Denise in hers
(an 8362, a Super Denise and a Lisa).

The cut is what it costs: a frame of Agnus's display DMA is 9.9 ms
through the blocks and **135 ms** through the chip's own memory pins,
because a DRAM cycle is six states and a block's slot interface is
one evaluation. So qemu-amiga runs the blocks -- and with
`AGNUS_CHIP_CHECK` it runs the WHOLE CHIP beside them on the same
chip RAM and compares the two fetch streams: **0 differences over 256
lines of a Workbench screen**, on an OCS machine and on an AGA one.
The blocks being a faithful cut of the chip is a measurement now.

**And six of those blocks are built TWICE, as the part the machine
has.** The chipset came in three generations and the difference is a
different piece of silicon, not a flag: an OCS Agnus has no BEAMCON0
and six bitplane pointers where Alice has eight and FMODE; a Denise
has 32 colour registers of twelve bits and 16-bit sprite shifters
where Lisa has 256 of 24 and 64. The emulator's machines have always
declared which chips they are, in the identification registers, and
the bridge now builds those. Building the AGA part for everything
worked -- a guest does not write the registers it has not got -- but
it was the wrong chip, and the point of the exercise is that the chip
decides.

Verified **in simulation only**; nothing here has been on an FPGA or in
an Amiga yet.

Each chip's doc has a "what is not implemented" section, and
[doc/roadmap.md](doc/roadmap.md) has them all in one column next to the
chip they belong to. They are gaps in behaviour, named rather than
discovered: where a register is involved it is stored and read back, so
software's mode-setting still works, and most carry a lint waiver that
has to be removed when the gap is closed.

| | |
|---|---|
| **OCS** | [CIA 8520](doc/cia8520.md), [Gary 5719](doc/gary5719.md), [Paula 8364](doc/paula8364.md), [Denise 8362](doc/denise8362.md), [Agnus 8367](doc/agnus8367.md), [Fat Agnus 8370](doc/agnus8367.md#fat-agnus--8370--8371), [Buster](doc/buster.md), [keyboard 6570](doc/kbd6570.md) |
| **ECS** | [Fatter Agnus 8372A](doc/agnus_ecs.md), [Super Denise 8373](doc/denise_super.md), [Gayle](doc/gayle.md), [Budgie](doc/budgie.md), [Fat Gary](doc/fatgary.md), [Ramsey](doc/ramsey.md), [Super Buster](doc/superbuster.md), [Amber](doc/amber.md), [DMAC](doc/dmac.md) |
| **AGA** | [Alice 8374](doc/agnus_alice.md), [Lisa](doc/denise_lisa.md), [Akiko](doc/akiko.md), [Bridgette](doc/bridgette.md) |

```
$ make check
lint: clean
...
amigachips: all checks passed     <- 56 testbenches

$ make mutants
mutants-cia8520:          all 16 mutations were caught
mutants-gary5719:         all 22 mutations were caught
mutants-paula_floppy:     all 24 mutations were caught
...                               <- 56 suites, 1434 mutations
mutants-denise_lisa:      all 55 mutations were caught
```

**2606 checks across 56 testbenches, and all 1434 mutations caught.**

Each chip's doc ends with its open questions — the things that need a
board, a scope or a document rather than more thought.

## Building and checking

```
make check      every testbench -- this is the one to run
make lint       Verilator -Wall over every chip and every pad layer
make mutants    put known bugs back and require a failure
make area       yosys cell counts
```

## Why mutation testing

`make check` printing a screen of `ok` means nothing on its own. A
testbench that has never been seen to fail is not evidence — in a
sibling project two separate rewrites of one testbench turned out to be
placebos that passed identically with the bug reintroduced, and both
printed a screen of `ok`.

So `tb/mutants-*.sh` puts each known bug back into the RTL and requires
the testbench to fail. The 16 mutations for the 8520 are: the two bugs
this code actually shipped with for an hour, four behaviours minimig's
CIA has that the real die does not, two places where the 8520 differs
from the 6526, and eight single-bit slips in decode, masking and
handshaking. A mutation that still passes is reported as
`NOT COVERED` rather than quietly ignored, and finding one is how the
port-read test got fixed.

## Layout

```
tools/             reading a pinout off a document, not by eye
rtl/common/        helpers shared by every chip
rtl/<chip>/        <chip>.sv        the functional core
                   <chip>_bus.sv    the real bus protocol
                   <chip>_pins.sv   pad layer: pinout and drive types
tb/                self-checking testbenches and mutation scripts
doc/<chip>.md      pinout, registers, what is verified, what is not
doc/pads.md        what a pad layer asserts, and what it does not
doc/roadmap.md     every chip in the family
```

## Provenance and licence

**GPL-2.0-only.** This is written with minimig, Minimig-AGA and WinUAE
open alongside as behavioural references, so it is not a clean-room
implementation and GPLv2 — the licence minimig and the wider Amiga FPGA
world use — is the honest choice.

Where a behaviour came from a specific source, the RTL says so at the
point it matters. The two that come up most:

* **Ronald van Dijk's pinout tables** (via `amiga-stuff.com`) for pin
  numbering and what each pin connects to in each machine.
* **the 6502.org forum's 8520 die dissection** for the differences
  between the 8520 and the 6526 — the 24-bit event counter, the
  one-cycle interrupt delay, and the pad drive types, none of which are
  in the datasheet.

## Warning

Nothing here has been in a real Amiga. Before it is, note that every one
of these sockets is **5 V TTL** and every FPGA that can run these cores
is 3.3 V or lower: wiring one directly to an Amiga's bus will eventually
destroy the FPGA, the Amiga, or both. Several pins are open-collector or
open-drain on the original die and must stay that way through any level
translation. Each chip's doc has the per-pin table.
