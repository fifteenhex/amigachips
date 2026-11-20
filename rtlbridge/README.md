# rtlbridge — the chips, as a library an emulator can link

Everything else in this repository is checked by testbenches this
project wrote, which is the weakest evidence there is: a core and a
testbench written by the same hand agree about the same
misunderstanding. This directory builds the verilated chips as a plain
static library with a C header each, so an **emulator** can drive them
instead — a local `qemu-amiga` tree does, and the testbench becomes
Kickstart.

    make            # build/libamigachips.a
    make check      # the bridge's own smoke tests
    make clean

One archive, not one per chip: each verilated model needs the verilator
runtime, and two static libraries that each carry a copy of it collide
at the host's link.

## What is wired

| header | RTL | in qemu-amiga |
| --- | --- | --- |
| `amigachips_cia.h` | `rtl/cia8520/cia8520.sv` | `hw/m68k/mos8520.c` — both CIAs of every machine |
| `amigachips_kbd.h` | `rtl/kbd6570/kbd6570.sv` | `hw/m68k/amiga_kbd.c` — the keyboard MCU |
| `amigachips_akiko.h` | `rtl/akiko/akiko.sv` | `hw/m68k/cd32_akiko.c` — ID, C2P, NVRAM I²C |
| `amigachips_paulaint.h` | `rtl/paula8364/paula_int.sv` | `hw/m68k/amiga_custom.c` — every interrupt in the machine |
| `amigachips_paulapots.h` | `rtl/paula8364/paula_pots.sv` | `hw/m68k/amiga_custom.c` — POTGO/POTGOR, the extra mouse buttons |
| `amigachips_paulafloppy.h` | `rtl/paula8364/paula_floppy.sv` | `hw/m68k/amiga_custom.c` — the disk bit engine, DSKSYNC, ADKCON |
| `amigachips_paulauart.h` | `rtl/paula8364/paula_uart.sv` | `hw/m68k/amiga_custom.c` — SERPER/SERDAT/SERDATR, bit by bit |
| `amigachips_blitter.h` | `rtl/agnus8367/agnus_blitter.sv` | `hw/m68k/amiga_custom.c` — every area blit the machine does |
| `amigachips_copper.h` | `rtl/agnus8367/agnus_copper.sv` | `hw/m68k/amiga_custom.c` — the display list, walked a frame at a time |
| `amigachips_paulaaudio.h` | `rtl/paula8364/paula_audio.sv` | `hw/m68k/amiga_custom.c` — four channels, mixed on the chip's own pins |
| `amigachips_agnusdma.h` | `rtl/agnus8367/agnus_bpldma.sv` + `agnus_sprdma.sv` + `agnus_ptrdma.sv` + `agnus_dma.sv` | `hw/m68k/amiga_custom.c` — every bitplane word and every sprite on the screen, fetched in the chip's own slots |
| `amigachips_beam.h` | `rtl/agnus8367/agnus_beam.sv`, built twice | `hw/m68k/amiga_custom.c` — VPOSR and VHPOSR, and BEAMCON0 on the machines that have it |
| `amigachips_agnus.h` | `rtl/agnus8367/agnus_alice.sv`, `agnus_ecs.sv`, `agnus_fat.sv` — the WHOLE chip | `hw/m68k/amiga_custom.c` — run beside the blocks with `AGNUS_CHIP_CHECK` and compared, fetch for fetch |
| `amigachips_paula.h` | `rtl/paula8364/paula8364.sv` — the WHOLE chip | measured, not the path: see below |
| `amigachips_denise.h` | `rtl/denise8362/denise8362.sv`, `denise_super.sv`, `denise_lisa.sv` — the WHOLE chip | measured, not the path: see below |
| `amigachips_debpl.h` | `rtl/denise8362/denise_bitplanes.sv`, built twice | `hw/m68k/amiga_custom.c` — every pixel's colour index, BPLCON1's scroll and the dual-playfield split |
| `amigachips_desprites.h` | `rtl/denise8362/denise_sprites.sv` + `denise_priority.sv`, both built twice | `hw/m68k/amiga_custom.c` — the sprite pixels, ATTACH, and whether a sprite is in front of the playfield |
| `amigachips_colortable.h` | `rtl/denise8362/denise_colortable.sv` | `hw/m68k/amiga_custom.c` — every pixel's colour, EHB and HAM included |
| `amigachips_amber.h` | `rtl/amber/amber.sv` | `hw/m68k/amiga_custom.c` — the A3000's line doubler, on the way to the monitor |
| `amigachips_gayle.h` | `rtl/gayle/gayle.sv` | `hw/ide/gayle.c` — the A600/A1200 IDE decode, interrupt and ID |
| `amigachips_gary.h` | `rtl/gary5719/gary5719.sv` | `hw/m68k/amiga.c` — the A500/A2000 overlay decision, and a map check |
| `amigachips_budgie.h` | `rtl/budgie/budgie.sv` | `hw/m68k/amiga.c` — the same, on an A1200 |
| `amigachips_denise.h` | `rtl/denise8362/denise8362.sv` | measured, not yet the default pixel path — see below |
| `amigachips_mobo.h` | `rtl/fatgary/fatgary.sv` + `rtl/ramsey/ramsey.sv` | `hw/m68k/amiga_mobo.c` — the A3000/A4000 `$DE0000` page |
| `amigachips_dmac.h` | `rtl/dmac/dmac_a3000.sv` | `hw/m68k/a3000_sdmac.c` — the A3000's SCSI DMA |
| `amigachips_dmac2091.h` | `rtl/dmac/dmac.sv`, built as the A590/A2091 part | `hw/m68k/a2091.c` — a Zorro II SCSI card for an A2000 |
| `amigachips_buster.h` | `rtl/buster/buster.sv`, `rtl/superbuster/superbuster.sv` | `hw/m68k/zorro3.c` — who answers an address, and who gets the bus |
| `amigachips_bridgette.h` | `rtl/bridgette/bridgette_8242.sv` | `hw/m68k/amiga_mobo.c` — the A3000's $DE0000 page crosses it |
| `amigachips_cia.h`, `_new_pins()` | `rtl/cia8520/cia8520_pins.sv` + `cia8520_bus.sv` | `hw/m68k/mos8520.c` with `CIA_PINS=1` — the DIP-40 part, E clock and pads |
| `amigachips_kbd.h`, `_new_pins()` | `rtl/kbd6570/kbd6570_pins.sv` | `hw/m68k/amiga_kbd.c` with `KBD_PINS=1` — the MCU on the end of a cable |
| `amigachips_akiko.h`, `_decode()` | `rtl/akiko/akiko_decode.sv` | `hw/m68k/cd32_akiko.c` — the CD32's ROM overlay and address decode |
| `amigachips_budgie.h`, `_xbus()` | `rtl/budgie/budgie_xbus.sv` | `hw/m68k/amiga_custom.c` with `BUDGIE_XBUS=1` — the byte lanes of every custom cycle |

## The survey: every module in rtl/, and where it is

83 modules. Not an assertion -- `make survey` in this directory reads
the build and prints the table, naming for each module the models
whose source list compiles it.

| | count | |
| --- | --- | --- |
| built as a bridge model | **50** | a top this library verilates |
| inside one of those | **15** | and `make survey` names which model, per module |
| pad layers (`*_pins`) | **22** | all driven from C by `make pads`; two of them in the library |
| reached by nothing | **0** | |

**The earlier version of this table was wrong, and wrong in the
flattering direction.** It called a module "inside a bridge model" if
it was neither a model nor a pad layer -- which is the definition of
the leftovers, not evidence of anything. Reading the build instead
found seven modules that were in no model at all: `akiko_cd`,
`akiko_decode`, `akiko_io`, `akiko_mem`, `akiko_i2s`,
`budgie_clocks` and `budgie_xbus`. They are siblings of `akiko.sv`
and `budgie.sv` rather than submodules of them -- nothing
instantiates them -- so nothing compiled them. All seven are now
bridge models with tests, and `amigachips_akiko.h` and
`amigachips_budgie.h` say what each one is for.

### The pad layers

**The claim this README used to make here was wrong.** It said a pad
layer could not be driven from C at all, and offered one experiment
(`cia8520_pins` reading back `00`) as proof of a limit. The limit was
the experiment: a C host has no wire, so there is nothing on the
other end of the pin for the chip to fight -- its released `'z`
resolves to zero and overwrites whatever the host put there.

Give the host a DRIVER and the two resolve exactly as a board would.
`mkpinwrap.py` generates one per pad layer:

```systemverilog
assign pin[i] = host_oe[i] ? host_drv[i] : 1'bz;
```

and `--tri1` makes every pin a pulled-up net, so a RELEASED pin reads
high the way a board's would rather than collapsing to zero. The same
chip then answers:

```
DDRA reads 5a (want 5a)
PA ff PB ff (the host drives both high)
```

`make pads` does this for all 22 and reports, per chip, how many of
its pins carried the host's value:

```
  agnus8367_pins            17 of  18 pins carried the host's value
  akiko_pins                85 of  85 pins carried the host's value
  cia8520_pins              26 of  26 pins carried the host's value
  ...
pad layers: 22 of 22 drivable from C, 0 failed
```

A pin that does NOT carry it is not a failure -- a chip driving its
own output pin is doing its job, which is what Agnus's eighteenth pin
is. Nothing carrying would be the failure, and that is what driving
the `inout` directly gives.

**Two of them are in the library and in qemu-amiga.** `KBD_PINS=1`
puts the keyboard MCU on the end of a cable -- `kbd6570_pins.sv`,
where KCLK and KDAT are open-drain pads and KDAT is bidirectional,
because the machine's acknowledge comes back on the wire the byte
went out on. Right-Amiga+E opens Workbench's Execute requester and
the typed text arrives, which is the whole path: the MCU's wire
format, the pads, CIA-A's shift register and the handshake that turns
the serial port round.

And `CIA_PINS=1`
builds `hw/m68k/mos8520.c` on `cia8520_pins.sv` instead of the core,
so every CIA access in the machine becomes a 6800-style bus cycle --
/CS low across an E high phase, the write taken at the fall --
through the chip's real bidirectional pads. Workbench 3.1 boots that
way, floppy and all. It is a switch and not the default because it
costs about twice the clocks per E period for behaviour that is
identical, and because an emulated CIA that cannot keep up with the
wall clock has to be allowed to fall behind (see
`MOS8520_MAX_ARREARS_NS`).

Two things that path found, neither of which any testbench here
could:

* **`sp_pull` has to be a fact about the CHIP, not about the wire.**
  A pad layer's pin reads the whole wire and the host is on it too;
  reporting the wire made KDAT's wired-AND feed itself and qemu-amiga
  recursed 167,000 frames deep into a segfault. The shim now releases
  the pin for one evaluation to see what the chip alone is doing.
* **A model that cannot keep up must fall behind, not spiral.** The
  catch-up in `mos8520.c` was an open loop: ask the clock how many
  ticks are owed, run them. Once a tick costs more than a tick's
  worth of wall time, the debt grows without limit and the BQL is
  held for all of it, which looks like a hang and is a feedback loop.

The other 20 have no host that needs them yet: an emulator asks "is
this chip answering", and that question is in the CORES as `dout_oe`,
`int2_pull`, `pa_oe` and the rest -- which is why Agnus, Denise and
Paula grew a `dout_oe` when the pad layers were built.

### What is still unwired, and why

Three of the seven modules found above are in the library with tests
and are not in qemu-amiga, and the reasons are different kinds of
thing -- which is worth keeping apart:

* **`akiko_mem`** needs a cycle with SIZ1/SIZ0 and A1/A0 to turn into
  four CAS strobes. QEMU resolves a RAM access in the TLB and never
  dispatches it to a device, so there is no cycle to hand it. A
  property of the emulator, not a cost.
* **`akiko_io` and `akiko_cd`** answer at offsets this project
  GUESSED -- Akiko's register map has never been published -- and
  qemu-amiga's own CD32 device uses the map the emulator community
  reverse engineered, which disagrees (INTREQ at $04 and INTENA at
  $08, against this project's $26 and $24). Fitting the RTL to the
  emulator would be inventing agreement. The disagreement is a real
  finding about the RTL's parameters and is recorded in doc/akiko.md.
  `akiko_cd` also has nothing to talk to: qemu-amiga models no CD
  drive.
* **`akiko_i2s`** is the DAC's serialiser, and qemu-amiga has no CD
  audio path to feed it.

`akiko_decode` IS wired: the CD32's ROM overlay decision is now made
by the chip (`hw/m68k/cd32_akiko.c`), which is this project's own
conclusion in code -- a CD32 has no CIA, so the overlay bit cannot be
CIA-A's. `budgie_xbus` is wired as a check on every custom-chip cycle
of an A1200 (`BUDGIE_XBUS=1`): 100,000 cycles of a Kickstart boot, 0
disagreements about which byte lanes to strike.

## Two ways to cut a chip, and what each costs

Most of the headers above take a BLOCK and give the host a
transaction: a line of fetches, a blit, a frame of copper, a second
of sound. Three of them take the whole CHIP and give the host its
PINS -- `amigachips_agnus.h`, `amigachips_denise.h` and
`amigachips_paula.h`. Same RTL; different place to cut.

The cut is the whole cost difference:

| | a frame |
| --- | --- |
| Agnus's display DMA, as blocks | **9.9 ms** |
| the WHOLE of Agnus, through her DRAM strobes | **135 ms** (and 540 with an Alice's 64-bit fetches, which need 32 master clocks a colour clock rather than 8) |
| Paula's five blocks, idle | **nothing** |
| the WHOLE of Paula, clocked whatever is happening | **11.6 ms** |
| Denise's blocks that qemu-amiga uses | **12.2 ms** |
| the WHOLE of Denise | **27.6 ms** |

A block is asked for a transaction and evaluated once a colour clock;
a chip is driven through its pins, and the DRAM controller inside
Agnus needs six states for a memory cycle whether anybody wants one
or not. A chip also does not know when nothing is happening, which is
why Paula's blocks cost an idle machine nothing and Paula costs it a
tenth of a core.

**And the two agree, which is the point of having both.**
qemu-amiga's `AGNUS_CHIP_CHECK=<file>` builds the whole Agnus beside
the blocks, feeds it the same registers and the same chip RAM, and
compares the two fetch streams line by line: **0 differences over 256
lines** on a Workbench screen, OCS and AGA. The blocks are a faithful
cut of the chip, and that is now a measurement rather than a belief.

## Built as the part the machine has

Six of these blocks are built TWICE, because the Amiga's chipset came
in three generations and the difference is not a flag a host passes
in -- it is a different piece of silicon:

| block | OCS/ECS | AGA |
| --- | --- | --- |
| `agnus_beam.sv` | no BEAMCON0 at all | BEAMCON0 and the programmable beam |
| `agnus_bpldma.sv` | six pointers, no FMODE | eight, FMODE, page mode |
| `denise_bitplanes.sv` | six planes, 16-bit shifters | eight, 64-bit |
| `denise_sprites.sv` | 16-bit shifters | 64-bit |
| `denise_priority.sv` | six planes to compare | eight, with BPLAM |
| `denise_colortable.sv` | 32 registers of twelve bits | 256 of 24, LOCT, the bank |

The host says which when it makes the model, and the machine is what
knows: in qemu-amiga an A500 declares an Agnus whose VPOSR reads $00
and a Denise with no identification at all, and an A1200 declares
Alice and Lisa. Building the AGA part for every machine WORKED --
an OCS guest does not write the registers it has not got -- but it
is the wrong chip, and the whole point of this bridge is that the
chip decides. A write to FMODE on an A500 now lands on a part that
has no FMODE, which is what happens on the real machine.

## What a host gets wrong

Each header says this for its own chip; these are the shapes the
mistakes come in, and **every one of them looks like "the chip is dead"
from the other side.**

* **A clock is not a clock.** The CIA's PHI2 period is *three* model
  clocks, because the pins go through free-running synchroniser flops;
  the pure logic blocks (interrupts, pots) need one per host event plus
  one for registered pins to settle. Clock too few and nothing moves;
  clock too many and a one-shot fires twice.
* **Inputs are SAMPLED, not read.** The CIA's ports, the pot pins. A
  host that sets a pin and reads the register in the same breath reads
  the previous sample.
* **Open-collector pins say "I am pulling low"**, never "I am driving
  high". The wired-AND is the host's: KDAT is the keyboard and the CIA,
  SDA is Akiko and the EEPROM.
* **Some sources are levels and some are pulses.** Hold a pulse and the
  bit comes back the moment software clears it; pulse a level and an
  interrupt that is still asserted is lost.
* **A chip with a wire needs the other end of it.** Paula's UART has a
  TXD pin and a bit rate; the shim is a UART too, framing those bits
  into bytes and taking its period from the same SERPER -- which is
  what a null-modem cable with both ends set the same amounts to.
* **A DECODER cannot be routed through, so ask it instead.** QEMU
  resolves an address through its own memory regions long before a
  device sees it; what Gary can still do is answer "what is this
  address?" -- which lets a host check its map against the chip -- and
  decide the one thing that is a decision rather than a route: whether
  the ROM is over address 0.
* **A bus MASTER needs a board, not a bus.** The Super DMAC starts
  cycles rather than answering them, so its host supplies memory and a
  WD33C93 as callbacks — and holds the DMA address counter, which is
  not in that chip at all: its package has no address outputs, only
  INC_ADD and /DMAEN for a counter elsewhere on the board.
* **A chip that is not a controller must not be asked to be one.** Gayle
  decides which chip select and which ATA register an address is; the
  task file is in the drive, and stays the host's. The interface returns
  what the chip DECIDED, not data.
* **Every bus cycle costs a tick**, so anything timed must be driven
  from one path that also generates the time-derived pins — see the TOD
  bug in the qemu tree's `AMIGA-RTL-CIA-NOTES.md`.

## What it has found

Faults no testbench in this repository could have found, because the
witness has no stake in this project's misunderstandings:

* Akiko's identification register was `$C0FFEE00`; CD32 Kickstart
  compares the second word with `$CAFE`, so it is `$C0CACAFE`. 24
  passing checks had asserted the wrong one.
* Akiko's NVRAM lines are **two** registers, data and direction.
* The keyboard MCU started its next byte while the machine still held
  KDAT low — a real race, fixed by `ST_ACK_END`, and visible from
  outside only as a key that repeats for ever.
* **Ramsey answered Fat Gary's `$DE0002`.** Both its registers are at
  odd addresses and its core took `addr[23:1]`, so it decoded the byte
  below each of them — including the A3000's hard-rekick flag, which is
  Gary's. A0 is pin 19 in Ramsey's own pin table. Two chips driving one
  address is invisible to any testbench that only visits a chip's own
  registers; it took asking *which chip answers this* with both of them
  in the same page.
* **Extra half-brite looked up the wrong register on AGA.** Index bit
  5 means "half brightness" and is not part of the register number;
  the AGA build reaches all 256 registers, so keeping it landed 32
  registers further up and the half-bright half of an EHB screen
  showed the next bank. On OCS the table is 32 entries and the mask
  happens by itself, which is why the chip's own testbench -- which
  builds the OCS part -- could not see it.
* **The blitter's data registers were permuted.** They run C, B, A --
  `$070`, `$072`, `$074` -- and the core had B, A, C, with its
  testbench bound to the same wrong addresses: 256 minterms passing
  over a map no program could use. Every blit that takes a channel
  from its register rather than from memory used somebody else's
  value.
* **Paula swallowed the second sync word of every sector.** Storing and
  syncing were one branch, so a word that matched DSKSYNC was never
  stored -- and every AmigaDOS sector begins with the sync word twice.
  Every sector came out a word short of where trackdisk expects it.
  Three more in the same chip's write path: it was a word late and a
  word short, and lost a bit off the front of the first word whenever
  Agnus answered late in a cell.
* **Nine of the Super DMAC's eleven A3000 register offsets were
  wrong**, transcribed from a driver's struct instead of counted out of
  it — and the testbench was transcribed from the same reading, so it
  agreed. 20 passing checks over a map no driver could use.
* **The A3000 DMAC decoded the WD33C93's two registers exactly**, where
  the real part has no A1 at all and selects the chip for a whole
  window. Kickstart writes SASR at `$49`; the machine hung with a black
  screen waiting for an interrupt it could not acknowledge.
* **Fat Gary could not say when it was answering**, and its pad layer
  drove its data pin for every read in the `$DE` page — Ramsey's
  registers included. It has a `dout_oe` now, like Agnus, Denise and
  Paula.

## What it costs

Several of these run on a free-running clock rather than on bus cycles, so
"that would be too slow" is a question with an answer rather than an
opinion. Both tests print theirs:

| | measured |
| --- | --- |
| the copper, a frame | **3.7 ms** — 18% of a core at 50 Hz |
| the audio, a second of four channels at the fastest period | **580 ms** — 58% of a core, and nothing at all while silent |
| the colour table, a frame: the whole table once a line | **0.3 ms** — 1.5% of a core |
| the colour table, a frame of HAM, pixel by pixel | **7.7 ms** — 38% of a core, and only on a HAM screen |
| the display DMA, a frame of three planes and eight sprites | **9.9 ms** — 49% of a core at 50 Hz, against 24.9 ms if every colour clock is clocked |
| the sprites, a frame of eight of them | **3.8 ms** — 19% of a core, and a fraction of that for the one under a mouse pointer |
| the beam counters, a frame of colour clocks | **4 ms** — 20% of a core, and nothing while no software is looking |
| the WHOLE of Denise, a frame of 640x256 pixels | **27.6 ms** — 138% of a core at 50 Hz |
| the whole of Denise, 320x256 with five planes | **17.1 ms** — 86% of a core |
| Denise's BITPLANE shifters, a 640-pixel three-plane screen | **11.9 ms** — 59% of a core, and the most expensive thing here |

The colour table's two rows are the same chip asked two different
questions, which is the other half of the habit: **a normal or
half-brite pixel is a function of its index, so read the table out
once; a HAM pixel is a function of the pixel before it, so there is
nothing to read out.**

The first two numbers are after the obvious halving, and the halving is
the same trick in both: **look at what the enable actually is.** The copper's
WAIT can only land on an even colour clock, so the beam is walked two
at a time; the audio block uses `cck` only as a level, never an edge,
so the enable is held high and every clock is a colour clock. Neither
changes a state the chip goes through.

**The display DMA's two-and-a-half is the same trick again, and the
same rule: don't clock a model on a clock it cannot act on.** The
fetch engine's registers move on a register write, a granted fetch and
the end of a line; the sprite engine's move on the start of a line and
a granted fetch. Everything else in both is combinational, so the
clock is skipped where neither can change. That is a claim about the
RTL rather than an approximation, so the bridge keeps the slow path --
`amigachips_agnusdma_clock_every()` -- and `test_agnusdma.c` runs a
whole frame each way and compares every fetch and every write into
Denise. Same answers, two and a half times the speed.

**The sprites are the clearest case of "pay for what is there".**
Both blocks are per pixel, and a frame of pixels through them is
eleven milliseconds -- but a sprite is sixteen pixels wide, so a host
that walks only the pixels its sprites cover pays for those and no
more. The worst case, eight sprites of 64 AGA pixels on every line,
is 3.8 ms; a Workbench screen with a mouse pointer on it is a
thirtieth of that. The host knows where to walk because it has
SPRxPOS, which Agnus wrote.

**The beam counters are the one that cannot be made cheaper, and the
lesson there is about WHEN, not how much.** A counter counts: there is
no state it can skip and no enable to read differently, so 3.5 million
colour clocks a second is what it costs -- about a fifth of a core.
What matters is that the work is SPREAD. Clocking a frame's worth
inside a register read holds the host's big lock for four
milliseconds, and in qemu-amiga that stopped the floppy's
half-millisecond slices arriving, so trackdisk gave up on a track it
was half way through and Workbench never booted. The same work in
quarter-millisecond slices, and only while something is reading
VPOSR, boots in 39.7 s against 33.4 -- which is the cost, paid
visibly.

**The bitplane shifters are the expensive one, and they are wired
anyway.** `denise_bitplanes.sv` is where BPLCON1's scroll and the
dual-playfield split live, and a renderer that pulls the bits out of
the fetched words itself -- which is what qemu-amiga did for years --
cannot do either. Every pixel of a screen is a bitplane pixel, so
there is no span to walk as there is for the sprites and no clock to
skip as there is for the fetch engine: the measurement started at
15.0 ms a frame and came down to 11.9 by holding the pixel enable
instead of pulsing it, and that is the floor. A renderer that draws
every frame pays it; qemu-amiga's draws when the display asks, which
is why Workbench still boots in the same 33 seconds.

**And the Denise row is why the whole pixel pipeline is not the
default either.** A
whole-Denise bridge exists and works -- `test_denise.c` feeds it
bitplane words the way Agnus does and takes pixels out, and the first
sixteen come out right -- but a frame of them costs more than a frame
is worth at 50 Hz, where every other chip here costs a fraction of
one. That is a measurement and not a refusal: the number is what says
where the line is, and it is the same line that made the colour table
a table-per-line rather than a lookup per pixel.

## Adding a chip

Add its name to `CHIPS` in the Makefile, set `SRC_<chip>` and
`TOP_<chip>`, write `<chip>_shim.cpp` and `amigachips_<chip>.h`, and
please a `test_<chip>.c` that checks the **library** — the things a host
gets wrong — rather than the chip, which `tb/` already does.
