# Every Amiga custom chip

The goal is all of them, usable two ways: as blocks in an FPGA design,
and as pin-compatible replacements for dead parts in real machines.

This file is the list and the running status. **Part numbers marked (?)
need checking against a board or a datasheet** — they are from memory
and memory is not a source.

Order is by what is *verifiable*, not by what is exciting. "It boots an
Amiga" is not the bar, because every chip below has failure modes that
boot an Amiga.

## The two deliverables, and what each chip has

This project has **three** deliverables per chip, and conflating them is
how a recreation ends up claiming more than it has. The split used to be
two, with the electrical layer and the pin numbering in one column; they
are separated here because one of them can be built from what is on hand
and the other cannot:

| | What it is | What it needs |
|---|---|---|
| **core** | a synchronous block with `out`/`oe` pin pairs instead of tristates, the registers, the behaviour | the chip's behaviour, which can be had from documents and cross-checked against open cores |
| **pads** | the bidirectional pads, the drive type of every shared line (open drain vs tri-state vs push-pull), the bus protocol at the pins | the chip's role on each line, which follows from the bus and from what else drives it |
| **pinout** | which signal is on which numbered pin, and the package | the chip's PINOUT, which is per-part information no amount of reasoning produces |

So the status columns below are per deliverable, and a chip is only
called **done** when it has all three:

| | Meaning |
|---|---|
| **done** | core + pads + pinout + testbench + mutations, all green |
| **✓\*** | every signal pin, with the supply pins the symbol does not draw left out |
| **core+pads** | the behaviour and the electrical layer, no pin numbering |
| **core** | core + testbench + mutations, all green; no pad layer yet |
| **wip** | started, not finished — the chip's doc says which blocks exist |
| — | not started |

What the pad layer is, what it asserts, and why its verification is
weaker than the core's is in **[pads.md](pads.md)** — read that before
putting any of this near a real machine.

The **gaps** column names what a core does not do. A gap is a behaviour
the real chip has that this one does not; it is recorded in the chip's
doc, usually carries a named lint waiver, and where a register is
involved the register is stored and read back so software's
mode-setting still works. An empty cell means no known gap.

**A gap is not the same as an UNVERIFIED fact, and conflating the two
makes this file dishonest in both directions.** A gap is behaviour that
is absent. An unverified fact is behaviour that is *present and
modelled* where the document does not say whether the model is right --
which direction a pin points, which clock edge a strobe is against,
where a boundary falls. Every chip here has some: Gary's /DTACK phase
against C1 and C3, and Agnus's DMA slot positions, are the two oldest
and neither has ever been counted as a gap, because there is nothing
missing to build.

Each chip's doc has its own list, and the distinction matters for what
to do next: a gap is closed by writing RTL, an unverified fact is
closed by a scope, a board or a document. No amount of RTL settles
whether CDAC_ is a quarter-period shift or a half.

## Where this has got to

**Every chip in the list has a core and a pad layer.** The core comes
with a self-checking testbench and a mutation suite in which every known
bug is reinjected and has to make the testbench fail. The pad layer
carries the bidirectional pads, the drive type of every shared line, and
the bus protocol at the pins; it is linted as a top module, which is all
the cover a tristate can honestly be given.

Building the pad layers changed the cores in one way worth recording:
Agnus, Denise and Paula each gained a **`dout_oe`** — "this chip is
answering" — because the chip bus cannot be driven from the read value.
DMACONR reads zero with DMA off, CLXDAT reads zero when nothing
collided, and VPOSR reads zero through the top field of a short frame;
all three are indistinguishable from "not my register" in `dout`, and
only one of them may drive the bus. Each of those chips now sweeps all
256 register addresses against the Hardware Reference Manual's list of
readable registers, in both directions.

**Every chip has a pin table**: seventeen complete and four with every signal pin. The CIA and Gary from their own
datasheets; Agnus, Denise, Super Denise and Paula from the *Amiga
Hardware Reference Manual*'s Appendix J, "Custom Chip Pin Allocation
List"; **Fat Agnus, the ECS Agnus, Ramsey, Amber, the DMAC, Super Buster and
Fat Gary** from the Amiga 3000 Rev 9 schematic, and **Alice and Lisa**
from the Amiga 4000 Rev B one — read off the symbols with
`tools/sym_pins.py` rather than transcribed by eye. Eight complete
tables, every pin of each package present exactly once, which is the
extraction's own check.

**Buster** (A2000 Rev 6) and **Gayle** (A1200 Rev 2, merged from three
fragments of its symbol) have every signal pin and not the supply
positions, which those symbols do not draw.

**Budgie** (128 of 128, A1200 sheets 4, 5, 7 and 12), **Akiko** (160 of
160, CD32 sheets 3, 4, 7 and 11) and **Bridgette** (100 of 100, A4000
sheets 6 and 13) were partial for a long time for one reason — "the
rest of the symbol has not been located" — and the thing that was
missing turned out to be a *search*, not a technique.
`tools/sym_find.py` asks the document which pages a designator appears
on and how many pin numbers are around each mention, which tells a
symbol from an entry in the key-components table; the nine missing
fragments came out of three commands. All three merges are
conflict-free and in each the supply pins land exactly in the gaps the
signal fragments left.

They found more than numbers, and the gaps column above says so:
**Akiko is most of a CD32** (a 32-bit chip RAM controller, the selects,
the joystick and keyboard, and the CD interface's eleven pins),
**Budgie is Fat Gary and Bridgette as well as a decoder** (`XD(0:15)`
against `D(0:31)`, and the whole clock tree), and **Bridgette has three
buses and no data strobes** — `PD(0:31)`, `CD(0:31)`, `XD(0:15)`, so
its 16-bit side is Zorro and not the chipset.

Bridgette is on the **A4000** and not on the A3000 Rev 9 at all: that
schematic has no symbol with the name and its `BRIDGE_DIR` and
`_BRIDGE` nets drive discrete buffers, which is why that machine has
the function and not the chip.

**The keyboard MCU** has its package from the *6500/1 One-Chip
Microcomputer* datasheet — the 6570-036 is the same die with different
mask-programmed firmware — so every chip in the list now has a pin
table. Which port bits carry KCLK and KDAT is not in it: that lives in
the mask ROM and in the keyboard's own wiring, so the package is known
and the assignment is not, which is the opposite way round from every
other chip here.

**So: 17 complete tables and four with every signal pin** and not the
supply positions their symbols omit. Every chip in the list has one,
and the pinout deliverable is closed for all 21.

Super Buster's is worth a line of its own: it confirms, independently of
the Zorro III specification, that **/MTCR is an output and /MTACK an
input** — the one correction that mattered most — and that /SLAVEn is
per slot, with five of them on an A3000 where an A2000 has seven.

Fat Agnus has **both** sources, and they disagree in three places
(pin 35; pins 56-57; the numbering of the data bus). All three are
recorded in the wrapper rather than resolved, and the schematic repairs
the appendix's damage at pin 18 and its six missing pins.

`tools/README.md` has the method and the six-and-two pairing rules,
each of which was added because a table came out wrong without it. The
only pin information still missing anywhere is which port bits of the
keyboard MCU carry KCLK and KDAT, which is in the mask ROM and not in
any package.

**`✓*` means the appendix is incomplete there and the wrapper says
where.** Three places:

* **Denise's mouse pins.** The appendix gives four (M0H, M0V, M1H, M1V)
  where quadrature decoding needs two signals per axis, so eight. Either
  the table is abbreviated or the second phase arrives elsewhere.
* **Fat Agnus's pin 18**, which the table gives as DMAL *and* RD1 *and*
  RST*, and its pins 15, 16, 42, 58, 82 and 83, which are absent
  (power and ground, presumably).
* **The ECS Agnus in its 120-pin PQFP** (an A600 or A1200's 8375). The
  appendix's table is the 84-pin PLCC, which the 8372A and the PLCC 8375
  share; the PQFP's numbering is not in it.

For the rest the chip's own pin table would still be a fabrication, so
those wrappers say so and leave the mapping to a constraints file. The
Zorro **slot** is a different matter and is fully known — see
[zorro.md](zorro.md) — so a backplane can be built even though Super
Buster's package cannot be matched.

**That makes all 21 chips "done"** by this file's own definition —
counting the four marked ✓\*, whose missing pins are the supply
positions the drawings omit. The README says the same.

"Done" here means the three deliverables, a testbench and a mutation
suite — not "complete". The **gaps** column is the honest remainder,
and the three entries large enough to name here are the ones the
completed pin tables made visible — all three now closed, with eight
new blocks between them:

* ~~**Akiko's memory controller, selects, I/O and CD interface.**~~
  **Closed**, in five blocks:
  `akiko_mem.sv` (the 32-bit chip RAM controller: Alice's /CAS fanned
  out to byte lanes, with DRA(0) saying which half of the word she
  means, 47 checks, 32 mutations),
  `akiko_io.sv` (the joypads, the keyboard's two wires, /LED, /MUTE and
  three interrupt lines, 39 checks, 21),
  `akiko_decode.sv` (/RAMEN, /REGEN, /ROMEN, /BLS, the overlay and the
  expansion port's /PUNT override, 31 checks, 24),
  `akiko_cd.sv` (**the CD interface**: the drive's serial command link
  and its subcode receiver, 45 checks, 26) and
  `akiko_i2s.sv` (the I²S audio path with its C2 pointer, 18 checks,
  19).
* ~~**Budgie's 32-to-16 bridge and its clock tree.**~~ **Closed:**
  `rtl/budgie/budgie_xbus.sv` makes /UDS and /LDS from SIZE and A0 and
  narrows the 32-bit bus to XD(0:15), with /DBR suppressing the lot
  while Alice has the chip bus (26 checks, 19 mutations); and
  `rtl/budgie/budgie_clocks.sv` is the nine-pin clock tree, three
  divider stages rather than Fat Gary's two because this chip is given
  the 28 MHz crystal (14 checks, 14 mutations).
* ~~**Bridgette's real part.**~~ **Closed:**
  `rtl/bridgette/bridgette_8242.sv` is the 8242 as its 100 pins
  describe it — four 16-bit paths, two latches, and /CBR taking the
  processor out of a chip-to-expansion transfer. 38 checks, 25
  mutations. `bridgette.sv` stays as the A3000's function, which is a
  different and also real thing.

## What is left in the gaps column

Eleven of the 21 chips still have an entry. They are not all the same
kind of thing, and the difference is what to do about each:

**Four were closed by asking a document a question nobody had asked**,
which is worth recording as a method:

* **Buster's /SLAVEn and XRDY.** /SLAVEn was in this chip's own pin
  table all along (pins 12-16) and is implemented now -- counted, so a
  bus collision is detectable. XRDY turned out to be **Gary's** pin
  (A2000 U102 pin 31) and was already implemented in
  `rtl/gary5719/gary5719.sv`. The question was not open, it was
  unasked.
* **Alice's BPAGEM.** Implemented: chip RAM page mode, a row already
  open not addressed again. The project's own lint waiver had the bit
  assignment recorded and it was followed rather than re-derived.
* **Lisa's /BURST, MDAT and /MLD.** All three were read wrong here.
  /BURST is the **colour** burst, not a memory burst -- the A4000
  schematic puts the net in a group with BLANK and the syncs. MDAT and
  /MLD are a serial read of the board's option straps through a
  74HCT166 fed by a jumper block labelled OPTIONS.
* **Paula's MFM write precompensation**, whose stated reason ("an
  analogue pin delay, so no digital behaviour to model") was half
  right: a core clock faster than a bit cell expresses a fraction of a
  cell as a whole number of clocks.

**Blocked on documents that do not exist.** The *addresses* in
**Akiko's CD register map**, and the **bit positions** of Super
Denise's ZDCTL/ZDBPSEL — this file listed the latter as work not done
until the claim it rested on ("BPLCON2 bits 8..7") turned out to have
no source and to be contradicted by the reference core, which puts bit
8 elsewhere. The behaviour is four lines once the positions are known;
guessing them would put a keying signal on the pin for whatever those
bits really select.

On Akiko: Its eleven pins are modelled and so is
the protocol's shape -- a serial command link, a subcode receiver, an
I²S audio path -- so what remains is narrow: which offset starts a
transfer, and what the command bytes mean. Every offset in
`akiko_cd.sv` is a parameter whose default [akiko.md](akiko.md) marks
as a choice rather than a fact.

**The rest are behaviour that could be built and has not been.** Each
is named in its chip's doc with what it would take, and no document is
missing for any of them -- they are work, not obstacles:

| Chip | What is not built |
|---|---|
| Fat(ter) Agnus | **closed but for one bit**: HCENTER (the half line that makes interlace work), the sync polarities (applied in the pad layer, where they belong), composite sync on /CSY with its serration, HARDDIS with the hardware fetch limits it removes, and the LIGHT PEN -- the /LP pin, the latch it fills and LPENDIS. What is left is four bits of BEAMCON0, and NONE of them is work waiting to be done: VARCSYEN has nothing left to select (the composite sync here is built from two syncs that already follow their own enables), and CSCBEN, BLANKEN and DISPLAYDUAL are blocked -- the first two change what /CSY carries with no citable definition of how, and the third is UHRES, whose register addresses are known and whose behaviour is in no document found. minimig decodes UHRES into a wire and stops there too. See [agnus_ecs.md](agnus_ecs.md#what-is-not-implemented) |
| ~~Super Denise~~ | moved to the blocked list: ZDCTL/ZDBPSEL's **bit positions** are not citable from anything on hand — see [denise_super.md](denise_super.md) |
| ~~Gayle~~ | **closed**: the slot's pins in `gayle_pcmcia.sv` (two card detects rather than one, which is what the pins are for), and the one shared /IORD//IOWR pair the package actually has |
| ~~Fat Gary~~ | **closed**: the four byte strobes from SIZ and A1/A0, and the one data pin, which the schematic's bus-index column puts on **D31** -- bit 7 of the upper-upper byte, the same bit an A500 Gary uses |
| ~~Ramsey~~ | **closed** for /BUFEN, CLK90 and RSPEED; /DMAEN moves to the blocked list -- the Developer Notes mark it "Reserved" and say nothing about what it counts |
| ~~Super Buster~~ | **closed**: quick interrupts (§3.5) with /SLAVEn driven back, /WAIT, /LOCK, /CINH and the buffer control set. Autoconfig turned out not to be this chip's at all -- its package has no CFGIN or CFGOUT pin |
| ~~Amber~~ | **closed** for the two external line stores -- three strobes, two 12-bit buses, no address pins because they are FIFOs. FIELD0-2 and field weaving move to the blocked list: three field signals where one would do, and nothing says what the other two carry |
| ~~DMAC~~ | **closed**: DAWR's pulse width, and the A3000 part's 32-bit bus with its 68030 /DSACK termination. IO_DX moves to the blocked list -- what CNTR bit 0 does is in no document found |
| ~~Alice~~ | **closed**: the sprite fetch width (FMODE 3..2), in both halves -- Alice fetches the extra words into the same register and holds the slot while it does, and Lisa assembles them |
| ~~Budgie~~ | **closed**: DRA(0) is Alice's lowest word-address bit and says which HALF of the 32-bit chip RAM word her 16-bit cycle is to -- settled by counting pins (her data bus is 16 bits, the array is 32, nineteen of her twenty word-address bits address it) rather than by finding a document. It fixed a real fault: an Alice WRITE strobed all four byte lanes, so every blit and every disk sector destroyed the word beside the one it wrote. See [budgie.md](budgie.md#dra0-which-half-of-the-word-alice-is-talking-to) |
| Keyboard MCU | which port bits carry KCLK and KDAT -- in the mask ROM, so this one IS blocked |

## What reading the arithmetic found: the two windows' units

Not a gap and not an unverified fact -- a **defect**, found by asking
what the standard register values mean rather than by any test failing.

**DIWSTRT/DIWSTOP's horizontal fields are in lores pixels and
DDFSTRT/DDFSTOP are in colour clocks**, two lores pixels each, while the
beam counter counts colour clocks. The standard values prove it both
ways: `$81`..`$1C1` is 320 lores pixels, which is the standard display
width, and `$38`..`$D0` is 152 colour clocks, which at 8 colour clocks a
lores word is the 20 words that fill it.

This project had the display window compared straight against the
colour-clock counter and the fetch registers doubled to match, so **both
windows sat twice as far right as they belong** -- a standard display
ran from colour clock 129 to the end of the line instead of 64 to 224,
with the right-hand third of every screen off the end. Denise had the
same mistake in its sprite comparison, which put **every sprite at twice
its programmed position**. Neither could fail a test that compared
addresses or counted words rather than naming positions, and none did.

Fixed in `agnus_bpldma.sv` and `denise_sprites.sv`, with the arithmetic
written out in [agnus8367.md](agnus8367.md#the-two-windows-are-in-different-units)
and [denise8362.md](denise8362.md), the testbenches naming every edge in
both units, and five mutations that put the old scaling back.

The sprite fix also built something the old comparison threw away:
SPRxCTL bit 0 is the **odd lores pixel**, half a colour clock, which is
how a sprite is positioned to one lores pixel.

## What counting pins found: DRA(0), on two chips

The last gap in the table above closed the same way the units did —
by asking what the numbers mean rather than by finding a document.

**Budgie** (A1200) and **Akiko** (CD32) each have a single DRAM address
pin, DRA(0), where Alice supplies ten. Both schematics give the rest of
the arithmetic: **Alice's own chip RAM data bus is sixteen bits** — her
DRD15..DRD0 are pins 83, 84 and 1..14, and there are no DRD16..DRD31 —
while **both bridge chips' buses are thirty-two** with four /CAS byte
lanes, and nineteen of Alice's twenty word-address bits address a 2 MB
32-bit array. So every access of hers is **half a long word**, and
DRA(0) is which half.

That closed a gap and fixed a fault at the same time. Both cores
strobed **all four byte lanes** for an Alice cycle, on the argument
that she fetches 32 bits at a time — which the pin count says she
cannot. On a read it is harmless; on a **write** it puts her word in
the half she addressed *and* in the one beside it, so every blit, every
disk sector and every copper MOVE into chip RAM destroyed the
neighbouring word. Each core now strobes two lanes, and moves the odd
word between the halves of its own bus -- the schematic's **bus index
column** puts Alice's DRD15..DRD0 on DRD(31:16), the half big-endian
gives the even word, so it is the *odd* word she cannot reach. That
last bit had to be read off a rendering: the text layer gives a
symbol's pin names and not the nets they land on, and taking the names
at face value got it backwards the first time.

It also settles what an AGA wide fetch *is* on these machines: with a
16-bit Alice bus a 32- or 64-bit FMODE fetch can only be several 16-bit
accesses inside one slot, which is exactly how the sprite and bitplane
engines fetch.

**And none of it is validated against hardware.** Every figure in this
file comes from simulation. Nothing here has been on an FPGA or in an
Amiga, and no amount of RTL changes that -- it needs a board, a
machine and a dead chip to replace.

## OCS — A1000, A500, A2000

| Chip | Part | Function | core | pads | pinout | gaps |
|---|---|---|---|---|---|---|
| **CIA** | 8520 ×2 | keyboard, mouse buttons, parallel + serial handshake, floppy control latch, timers, /INT2 and /INT6 | ✓ | ✓ | ✓ | — |
| **Gary** | 5719 | bus glue: chip-select decode, /DTACK and /VPA generation, ROM overlay, floppy signal steering, reset | ✓ | ✓ | ✓ | — |
| **Paula** | 8364 | 4-channel audio DMA with modulation, the disk bit shifter with MFM write precompensation, serial UART, the interrupt controller, paddle inputs, DMAL | ✓ | ✓ | ✓ | — (unverified: the four precompensation amounts, and how wide a window the real part looks at) |
| **Denise** | 8362 | bitplane shifters, 8 sprites, playfield priority, collision detection, HAM, the colour table | ✓ | ✓ | ✓ | — |
| **Agnus** | 8361/8367 | DMA slots, beam counters, copper, blitter (fill and line), bitplane and sprite DMA, audio and disk pointers, refresh, ERSY external sync | ✓ | ✓ | ✓ | — |
| **Fat Agnus** | 8370 / 8371 | Agnus plus a DRAM controller and clock generation, 512K chip RAM | ✓ | ✓ | ✓ | — |
| **Buster** | 5721 (?) | Zorro II arbitration, bus buffers, and each slot's /SLAVEn counted so a bus collision is detectable | ✓ | ✓ | ✓* | — (unverified: what changed between revisions 7, 9 and 11) |
| **Keyboard MCU** | 6500/1, 6570-036 | the KDAT/KCLK protocol into CIA-A, the handshake and resend, the reset warning | ✓ | ✓ | ✓ | which port bits carry KCLK and KDAT (mask ROM and keyboard wiring) |

Docs: [cia8520](cia8520.md), [gary5719](gary5719.md),
[paula8364](paula8364.md), [denise8362](denise8362.md),
[agnus8367](agnus8367.md), [buster](buster.md),
[bridgette](bridgette.md), [kbd6570](kbd6570.md). And
[pads.md](pads.md) for the pad layer, which every chip has.

## ECS — A500+, A600, A1200, A3000, A4000

| Chip | Part | Function | core | pads | pinout | gaps |
|---|---|---|---|---|---|---|
| **Fat(ter) Agnus** | 8372A / 8375 | 1 MB or 2 MB chip RAM, the programmable beam, DIWHIGH | ✓ | ✓ | ✓* | BEAMCON0's sync polarities, HCENTER |
| **Super Denise** | 8373 | border blank, sprites in the border, KILLEHB, super-hires, the genlock bits and /ZD | ✓ | ✓ | ✓ | ZDCTL/ZDBPSEL — **blocked**: the bit positions are not citable ([why](denise_super.md)) |
| **Gayle** | 5721 / 391010 (?) | Gary's job on an A600/A1200, plus IDE and its I/O strobes, the PCMCIA slot's pins, ROM mapping, /DSACK and /DTACK | ✓ | ✓ | ✓* | — |
| **Budgie** | 391425 | A1200 decode, port sizes, holding the CPU off the chip bus, Alice's strobes fanned out, the 32-bit data path, the chipset's 16-bit bus and strobes, the clock tree, all five /CAS | ✓ | ✓ | ✓ | DRA(0) (one pin, no derivable purpose) — (unverified: what CAS_XX_ denotes; whether CDAC_ shifts a quarter period or a half) |
| **Fat Gary** | 390540 | A3000/A4000 32-bit decode, port sizes, the bus timeout, /RAMSLOT and /FPUCS, the clocks, the four byte strobes, the one data pin on D31 | ✓ | ✓ | ✓ | — |
| **Ramsey** | 390541 | A3000/A4000 DRAM controller: page mode, refresh, 68030 burst cycles, /STERM and /WAIT, four banks, four byte lanes, /BUFEN, CLK90, the RSPEED strap | ✓ | ✓ | ✓ | /DMAEN — **blocked**: the Developer Notes mark it "Reserved" and say nothing of what it counts |
| **Super Buster** | 390539 | Zorro III: the multiplexed cycle, multiple transfers, the bus collision, Zorro II timing, registration, quick interrupts, /WAIT, /LOCK, /CINH and the buffer control set | ✓ | ✓ | ✓ | — |
| **Amber** | 390538 | the A3000's line doubler, driving the board's two line stores as the FIFOs they are | ✓ | ✓ | ✓ | FIELD0-2 — **blocked**: three field signals, and no source for what two of them carry |
| **DMAC** | 390563 / 8727 (?) | SCSI DMA for the A590, A2091 and A3000, DAWR's pulse width, and the A3000 part's 32-bit 68030 slave bus | ✓ | ✓ | ✓* | IO_DX — **blocked**: what CNTR bit 0 does is in no document found |
| **Picasso IV** | Village Tronic, 1996 (board logic; the CL-GD5446 is retrochips') | the Zorro III RTG card: AutoConfig, the register and frame-buffer windows, the byte lanes, the bank byte, the flash, the flicker-fixer bytes | ✓ | — | — | the flicker fixer and the Zorro II mode; every window but cirrusfb's two is from WinUAE and unverified |

Docs: [agnus_ecs](agnus_ecs.md), [denise_super](denise_super.md),
[budgie](budgie.md), [fatgary](fatgary.md),
[superbuster](superbuster.md), [amber](amber.md), [dmac](dmac.md),
[ramsey](ramsey.md), [gayle](gayle.md). And [zorro](zorro.md) for the
expansion bus itself, which Buster and Super Buster share.

## AGA — A1200, A4000, CD32

| Chip | Part | Function | core | pads | pinout | gaps |
|---|---|---|---|---|---|---|
| **Alice** | 8374 | the AGA Agnus: eight bitplanes, FMODE's wide bitplane **and sprite** fetch, BSCAN2, BPAGEM (chip RAM page mode), 2 MB chip RAM | ✓ | ✓ | ✓ | — |
| **Lisa** | 391227 (?) | the AGA Denise: eight bitplanes, 64-bit shifters, 256 colours of 24 bits, HAM8, BPLAM, PF2OF, the 32-bit data bus, the colour burst gate, and the serial read of the board's option straps | ✓ | ✓ | ✓ | — (unverified: where the burst window falls, in colour clocks) |
| **Bridgette** | 8242 (?) | A4000 three-bus latching switch: PD(0:31), CD(0:31), XD(0:15), half enables each side, two latches, /CBR | ✓ | ✓ | ✓ | — (unverified: which way /CBR, CBR_DIR and XSTORED point) |
| **Akiko** | 391563 | CD32 only: chunky-to-planar, the NVRAM's two wires, the identification, the 32-bit chip RAM controller, the address decode, the joypads, the keyboard, /LED, /MUTE, the interrupts, **and the CD interface** -- the drive's serial command link, its subcode receiver and the I²S audio path | ✓ | ✓ | ✓ | the CD register map's *addresses* and the command bytes' meaning ([why](akiko.md#what-is-not-implemented)) — (unverified: the serial clock edges; what _CPU carries) |

Docs: [agnus_alice](agnus_alice.md), [denise_lisa](denise_lisa.md),
[akiko](akiko.md), [bridgette](bridgette.md).

**Bridgette is in this table and not the OCS one**, which is where this
file used to put it: it is on the A4000 Rev B schematic and on no
earlier board here.

It has a **second core**, `rtl/bridgette/bridgette.sv`, which is not a
chip and so has no row of its own: it models the A3000's *function* of
reaching a 16-bit chipset from a 32-bit CPU, which that machine does in
discrete logic. Both are counted under this one entry, and
[bridgette.md](bridgette.md) says why there are two.

Paula is unchanged from OCS through AGA, so the 8364 entry covers every
machine.

## Zorro cards

Boards, not chips: each is a core on the slot port (`z_req`/`z_ack`, as
the Picasso IV's), with the AutoConfig block they share in
`rtl/zorro/zorro_autoconfig.sv` (Zorro II and III, from the Zorro III
Bus Specification chapter 8).

| Card        | Bus            | Function                                                                                                                                        | core | gaps                                                                                      |
| ----------- | -------------- | ----------------------------------------------------------------------------------------------------------------------------------------------- | ---- | ----------------------------------------------------------------------------------------- |
| **zvirtio** | Zorro III, 64K | virtio-mmio transports behind AutoConfig, /INT2; an invented board (IDs $07DB/$56)                                                              | ✓    | no bus master: the device side must reach Amiga memory itself ([why](zvirtio.md))         |
| **A2065**   | Zorro II, 64K  | Commodore's Ethernet card: retrochips' Am7990 LANCE, 32K of buffer RAM, the SIA's part of the wire as two byte streams                          | ✓    | the ROM's contents and the LANCE address decode are not documented ([a2065.md](a2065.md)) |
| **A4091**   | Zorro III, 16M | Commodore's SCSI card: retrochips' NCR 53C710 as a bus master, the boot ROM that is also the AutoConfig space, DIP switches, the SCSI connector | ✓    | the Zorro III master protocol and quick interrupts ([a4091.md](a4091.md))                 |

## Notes on difficulty

Roughly in order of how hard each is to get *right*, which is not the
same as how big it is.

**Self-contained, verifiable in isolation.** The CIAs, Gary, the
keyboard MCU, Ramsey, Buster. These have a bus on one side and pins on
the other, no video timing, and a testbench can drive them to a definite
answer. Gary is the smallest useful chip in the machine and the natural
second one.

**Self-contained but large.** Paula. Four audio channels with their own
DMA state machines, a disk bit shifter with a word-sync comparator --
the MFM encoding is the CPU's job and not the chip's -- a UART, the
paddle counters, and the machine's interrupt controller.
Each part is independently testable, which is why it comes before the
display chips.

**Needs a timing model shared with other chips.** Denise and Agnus
cannot be done separately in any real sense: Agnus owns the beam
counters and the DMA slots, and hands Denise bitplane data on a schedule
that is only correct relative to the beam. Doing these means first
building the shared timing foundation —

* a master clock model (28.37516 MHz PAL / 28.63636 MHz NTSC) and the
  CCK/CDAC phases derived from it,
* the horizontal and vertical beam counters with the right line and
  frame lengths, including the half-line behaviour,
* the DMA time-slot table for a scanline, and the priority order between
  refresh, disk, audio, sprites, bitplanes, copper, blitter and the CPU.

That slot table is the single most important piece of the whole
chipset, and the one most worth getting from a primary document rather
than from recollection. Until it is written down and verified, Agnus
work is guesswork.

**Hard for a different reason.** Akiko's chunky-to-planar is simple
logic with no public specification; the CD interface has even less.
Amber is a line doubler whose exact filtering nobody documented.

## The deliverables, per chip

See the table at the top of this file for the three, and
[pads.md](pads.md) for the second and third. In short: the core is what
a whole-Amiga-on-FPGA build instantiates, the pad layer is what a
replacement part needs electrically, and the pin numbering is what makes
it a drop-in.

The pad layer is deliberately kept free of logic, because tristates are
the one thing Verilator cannot simulate honestly. Everything testable
lives below it — which is why a pad layer that needed a decision made
in it (Paula's "am I answering?") was answered by changing the core
instead.

## Hardware, eventually

No board exists yet for any of these. Before one does, the problems that
apply to every chip in the list:

* **5 V.** Every one of these sockets is 5 V TTL. Any FPGA that can run
  these cores is 3.3 V or lower, so every pin needs level translation,
  bidirectional on the data and port pins.
* **Open-collector and open-drain pins must stay that way** through the
  translation. This is per-pin information and it is recorded in each
  chip's doc as it is found.
* **Package.** DIP-40 and DIP-48 are solvable with an adapter board. The
  PLCC-84 and PLCC-120 parts (Agnus, Alice, Lisa) are a much harder
  mechanical problem, and the pin counts are high enough that a small
  FPGA runs out of I/O before it runs out of logic.
* **Speed.** A replacement has to answer within the original's timing.
  For the CIAs, with a 709 kHz bus, that is not a constraint. For Agnus,
  which has to hand Denise a word every 280 ns on a fixed schedule, it
  is the whole problem.

The FPGA hardware on hand is tracked in the sibling `fpgaslop` project
(an Alibaba AS02MC04, Kintex UltraScale+ XCKU3P) and `ebazfuntime` (an
EBAZ4205, Zynq XC7Z010). Neither is a sensible host for a drop-in
replacement — both are PCIe/SoC cards, not small 5 V-tolerant boards —
but both are fine for bringing the cores up and for a
whole-Amiga-on-FPGA build alongside the `smol68k` CPU core.
