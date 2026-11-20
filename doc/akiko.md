# Akiko 391563 — the CD32's extra chip

Status: **core and pads** — 24 checks, 22 mutations, 762 cells / 265 flops. Verified
in simulation only. `rtl/akiko/akiko.sv`.

Pads and pinout: `rtl/akiko/akiko_pins.sv` — the electrical layer and
**160 of 160 pins**, from the CD32 Rev 4 schematic, where the symbol is
drawn across five sheets (3, 4, 7 and 11, plus the key-components table
on 2) — found with `tools/sym_find.py`, merged with
`tools/sym_merge.py`, no conflicts. See [pads.md](pads.md).

## Akiko is most of a CD32

The pin table says so, and nothing else here had. Besides the three
jobs this file used to list, the package carries:

| What | Pins |
|---|---|
| a 32-bit **chip RAM controller** | `DRD(0:31)`, `CAS_`, `CAS_LL_`, `CAS_LM_`, `CAS_UM_`, `CAS_UU_`, `RAS_`, `WE_`, `BWE_`, `DRA(0:1)`, `BDRA(1)` |
| the **selects** | `_RAMEN`, `_REGEN`, `_BLS`, `_DBR`, `_ROMEN`, `_PUNT`, `_CPU`, `_SCANEN` |
| the 68020 bus | `A(0:23)`, `D(0:31)`, `SIZE_0/1`, `_DSACK0/1`, `_AS`, `_DS`, `R_W`, `_BR`, `_BG`, `_BEER`, `CPUCLK`, `_RESET` |
| **I/O** | `_FIRE_0`, `_FIRE_1`, `_KB_CLOCK`, `_KB_DATA`, `_LED`, `_MUTE`, `_INT2`, `_INT3`, `_INT6`, `IOP_0`, `IOP_1` |
| **the CD interface** | below |

So a CD32 without Akiko has no memory controller, no joystick buttons
and no keyboard, not merely no CD and no chunky-to-planar. The work
Budgie does on an A1200 (see [budgie.md](budgie.md)) is in here too,
which is why the CD32 has no Budgie.

All four are now modelled, in blocks of their own:

| | What | Checks | Mutations |
|---|---|---|---|
| `rtl/akiko/akiko_mem.sv` | the chip RAM controller: Alice's /CAS fanned out to byte lanes with DRA(0) saying which half she means, /RAS and /BWE passed on, BDRA(1), the 32-bit data path and its half-word move | 47 | 32 |
| `rtl/akiko/akiko_io.sv` | the joypad buttons, the keyboard's two wires, /LED, /MUTE and the three interrupt lines | 39 | 21 |
| `rtl/akiko/akiko_decode.sv` | /RAMEN, /REGEN, /ROMEN, /BLS, the ROM overlay and the expansion port's /PUNT override | 31 | 24 |
| `rtl/akiko/akiko_cd.sv` | **the CD interface**: the drive's serial command link and its subcode receiver | 45 | 26 |
| `rtl/akiko/akiko_i2s.sv` | the I²S audio path out to the DAC, with the C2 pointer | 18 | 19 |

132, 77, 44, 263 and 200 cells respectively.

The memory controller is the job `rtl/budgie/budgie.sv` does on an
A1200, with one structural difference the pins show: there is **no
`RAS_0_` and no `RAS_1_`**, because a CD32 has one bank of 2 MB and no
trapdoor to add another, so /RAS passes through where Budgie splits
it. The lane rule is the same and is written out again rather than
shared — see [budgie.md](budgie.md) for the reasoning and
`akiko_mem.sv` for why the duplication is a decision.

## The selects, and how the project settled them

Not by reasoning: by noticing it had **already read three of these
names off other chips' symbols**.

| | What settled it |
|---|---|
| `_RAMEN`, `_REGEN` | INPUTS on Fat Agnus (pins 25, 23) and on Alice (25, 23). So whoever drives them is the machine's decoder — Fat Gary on an A3000, Gayle on an A1200, this chip on a CD32. |
| `_ROMEN` | Gayle has it, at pin 21. |
| `_BLS` | the **blitter slowdown**, which Gary's own specification defines and `rtl/gary5719/gary5719.sv` quotes: asserted when the CPU is in the BANK6 area, and *not* qualified by the cycle. An input on the 8367 (14) and on Alice (19). |
| `_DBR` | an output on Alice (20) and an input on Gayle (29), so an input here. |

The three no other chip has were settled by **where the net goes**,
which is the strongest evidence a schematic gives:

* **`_PUNT` is an input: the expansion port's override.** The net
  appears twice away from Akiko — on the ten-pin expansion header on
  sheet 10 beside `_ROMEN`, `ROMDS`, `_INT2`, `_INT6`, `_FIRE0` and
  `_FIRE1`, and in the 1K pull-up pack R954C on the same sheet. A
  signal that goes to a connector *and* has a pull-up is one an
  external card pulls low. Which makes it Gayle's `_OVR` by another
  name, and the decode goes quiet for the whole cycle when it is
  asserted.
* **`_CPU` is an input**, driven by a 74F86 XOR gate on sheet 3 (U37,
  pins 12 and 13 in, 11 out). This file used to list it among the
  selects, which implied an output and was wrong. What the two XOR
  inputs are needs net tracing the text layer does not support, so the
  pin is accepted and not used.
* **`_SCANEN` is a test pin, not a select.** It is in the
  PROCESSOR/SYSTEM INTERFACE block beside `_RESET` and `_BEER`, and
  the net `TEST` is in the same pull-up pack as `_PUNT`. Scan enable
  is the standard name for the pin that puts a chip's flip-flops into
  a shift chain for manufacturing test. This core has no scan chain,
  so the pin is accepted and required to be inactive.

## The CD32 has no CIA, and that is why the overlay is Akiko's

Two searches of the schematic find no `8520`, no net named `CIA`, and
no `U7` or `U8` designator; the key-components table goes from Akiko
straight to the ROM. The parts are the 68EC020, Alice, Paula, Lisa,
Akiko, the ROM, the NVRAM, the DAC, the DRAM and glue.

That is consistent with what else is on this package — the keyboard,
the LED and the interrupt lines are all CIA-A's jobs elsewhere — and it
has a consequence: **the ROM overlay bit has to be Akiko's**, because
on every other Amiga it is CIA-A's. `akiko_decode.sv` holds it, set by
reset so the 68020 can fetch its vectors out of ROM and cleared by a
register write.

A conclusion from an absence is weaker than one from a presence, and
this is one: a schematic can be abridged. It is recorded as an
inference rather than a fact.

## The CD interface

Eleven pins, in three groups, on a sheet titled **SUBCODE/COMMAND
I/F** — and they are modelled now, which they were not for a long time
because "no public specification" was being used to excuse not
modelling the *interface* when what is unpublished is the *register
map*. Those are different things.

| Group | Pins | What it is |
|---|---|---|
| command | `IF_CLK` (76), `IF_DATA` (77), `IF_DIR` (78) | a clock, one data wire and a direction. There is no other thing three wires can be: a shift register. `akiko_cd.sv` |
| subcode | `SUB_SCOR` (88), `SUB_CLK` (89), `SUB_DATA` (90), `SUB_WFCLK` (91) | the CD subcode stream — a bit clock, data, a word clock, and SCOR marking a block start. Not Commodore's to specify: subcode is part of the Compact Disc standard. `akiko_cd.sv` |
| audio | `DA_BCLK` (59), `DA_LRCLK` (79), `DA_DATA` (82), `DA_C2PO` (83) | I²S out to U31, an **LC78835** 16-bit DAC, plus the **C2 pointer**. Specified by the DAC, not by Commodore. `akiko_i2s.sv` |

**`DA_C2PO` is the pin worth knowing about.** CD audio is protected by
two layers of Reed-Solomon, and when the second fails the decoder
cannot correct the sample — it can only say so. That flag is the C2
pointer, and what a player does with it is interpolate from the
neighbours. A pointer that is dropped, or that arrives a word late and
marks the wrong sample, turns a scratched disc's faint tick into a
full-scale click, because an uncorrected sample is not a small error:
it is a random number. So the flag travels *with* its sample in
`akiko_i2s.sv`, and the mutation suite has a case for each of those two
failures.

**And the CD audio never touches the CPU** — which the pinout is what
proves. The samples go drive → Akiko → DAC, and `_MUTE` (93) is on the
same package for the same reason.

### What is still a gap, precisely

The register map's **addresses**, and what the command bytes **mean**.
Not the interface: a CD32 build now gets a working shift engine, a
working subcode receiver and a working I²S output, attached to offsets
nobody has confirmed. Every offset is a parameter with a default —
`CD_DATA`, `CD_CTRL`, `CD_STATUS`, `CD_SUBCODE` — exactly as
`akiko.sv` already treats the NVRAM's register, and the defaults are
choices rather than facts.

What exists publicly was reverse engineered from the CD32's own
firmware by emulator authors and is not documented anywhere this
project can cite. Inventing a command set would produce a block that
passes its own testbench and nothing else.

### And what is unverified rather than missing

Which clock edge each serial group uses. `akiko_cd.sv` shifts out on
IF_CLK's falling edge so the data is stable across the rising one, and
samples a received bit on the rising edge; that is the ordinary
convention and the only one that works without a timing
specification, and it is the sort of thing a scope settles in a
minute. The same goes for `akiko_i2s.sv`, except that there the DAC's
datasheet is the authority and I²S is what it asks for.

The CD32 is an A1200 with a CD drive and this chip. Akiko does three
jobs this project set out to model: it converts chunky pixels to
bitplanes, it runs the CD-ROM drive, and it gives software two wires to
talk to a serial EEPROM with. Two of the three are here.

| | Address |
|---|---|
| identification | `$B80000`, reads `$C0CACAFE` |
| chunky-to-planar data port | `$B80038` |
| the two-wire port | `$B80030` (a parameter — see below) |
| the CD interface | the rest of `$B8xxxx`, decoded, reads zero |

## Chunky to planar, and why a chip was built for it

Every other machine of the era drew into a **chunky** framebuffer: one
byte per pixel, the layout every 3D renderer and every port from a PC
wants. Amiga display hardware reads **bitplanes**: eight separate bit
arrays, one per bit of the colour index. Converting between them is a
32×8 bit transpose, and in software on a 68020 it cost more time than
the rendering did — which is why the CD32's 3D games would have been
slideshows without this chip.

The port is a buffer of 32 pixels:

* write **eight longwords** — 32 chunky pixels, one byte each;
* read **eight longwords** — one per bitplane.

Plane *p*, bit *n*, is bit *p* of chunky pixel *n*, with **pixel 0 in
the MSB** because that is the Amiga's bitplane convention. Get the
endianness of that wrong and the picture comes out mirrored in blocks of
32, which is a distinctive enough failure to be worth a check of its
own.

Two details are not guessable from the description and are each a
mutation:

* **a word write is two pixels, the first in the high byte.** The 68020
  writes a longword as it sees memory, big-endian.
* **a plane read advances on the second word cycle only.** A longword
  read is two word cycles, high half first; a counter that advanced on
  both would return planes 0, 2, 4, 6 and then repeat, which looks like
  a transpose bug and is not one.

A write also **restarts the read order**, so software fills the buffer
and reads from plane 0 without having to reset anything — which is how
the real chip is used in a loop.

## The two wires to the NVRAM

The CD32 keeps its settings, and a game's saves, in a small serial
EEPROM on an I²C bus. **Akiko contains no I²C logic**: software
bit-bangs the protocol through two bits of one register, which is why
this is a register and a pair of pads rather than a state machine, and
why it can be implemented honestly without knowing anything about I²C
beyond its electricals.

Those electricals are the whole of the behaviour, and they are the part
a core gets wrong:

* the two lines are **open-drain with pull-ups**. A device drives a line
  low or lets it go; nothing ever drives one high. So the core's outputs
  are `sda_pull` and `scl_pull` — *drive low* enables — and writing a
  **zero** to a bit is what pulls its line down.
* **a read returns what the lines actually are**, not what was last
  written. A device holding SDA low during its acknowledgement is the
  entire point of the protocol: a register that read back its own value
  would make every write appear to succeed and every read return the
  data software just sent. The testbench reads a bit back while the
  model device holds it low, which is the check that distinguishes the
  two implementations.
* **reset releases both lines.** An idle I²C bus is both lines high. A
  core that reset the drive enables to "drive low" would hold the bus in
  a permanent start condition and the EEPROM would never respond —
  and because software's first act is to release the lines anyway, a
  testbench that only looks after initialisation would never see it.

### The direction register, which this core did not have

The port is **two** registers, not one: the data at `$B80030` and the
**direction** at `$B80032`. A line is driven only where its direction
bit says so, and driving a one on an open-drain line is the same as
letting go — so what reaches the wire is `direction AND NOT data`.

This core had the data register alone and pulled a line low whenever
its bit was written zero. Software that sets the direction first and
walks the data after — which is what the CD32's NVRAM code does — then
drove both lines low the moment it touched `$32`, because a write
anywhere in the longword landed in the one register this had. The two
independent emulator models of this chip (qemu's `cd32_akiko.c`, from
the CD32 developer documentation, and UAE) both have the pair, and
wiring this core into an emulator is what made the absence visible.

### What is a parameter, and why

**Which register the two wires are in, and which bits of it.** The
offset `$30` and bits 7 (SCL) and 6 (SDA) **of the byte at `$30`** are
what both emulator models have; this core's bus is 16 bits, so in its
word cycle they are bits 15 and 14. They stay parameters —
`I2C_OFFSET`, `I2C_SDA_BIT` and `I2C_SCL_BIT` — because the sources are
emulators rather than a datasheet. The *behaviour* is what this
core is asserting; the address is a number to be corrected by anyone
with a CD32 and a logic analyser, in one place, without touching the
logic.

## The identification

`$B80000` reads **`$C0CACAFE`**. It is a joke and it is also the
documented way to detect a CD32, so it has to be exactly that value —
software that reads something else decides it is on an A1200 and uses
the software chunky-to-planar path, which works, slowly, and is
therefore a bug nobody reports as a bug.

**And this core had it wrong until the ROM was asked.** It read
`$C0FFEE00`, which is a value that circulates and looks right. CD32
Kickstart 3.1 settles it, at offset `$00665E`:

    43 f9 00 b8 00 02     lea     $B80002,a1
    0c 51 ca fe           cmpi.w  #$CAFE,(a1)
    66 4a                 bne.s   ...

It loads the **second word** of this register and compares it with
`$CAFE`, branching away from the Akiko path if it differs — so the low
word is `$CAFE` and `$C0FFEE00` makes a CD32 detect itself as an A1200
and never use the chunky-to-planar port it is named for.

No testbench here could have found that: a testbench asserts the value
its author chose, and this one did, with 24 checks passing against the
wrong constant. Wiring the chip into an emulator and letting the real
ROM read it found it in the first minute. It is the clearest argument
in this project for the `rtlbridge/` work.

Read as two word cycles like everything else here.

## What is not implemented

**The CD register map's addresses, and what the command bytes mean.**
The interface is modelled (above); where it answers is a set of
parameters. That is the one gap in this project where the information
is known to exist and to be unpublished.

**Two faults in akiko_pins.sv, found by compiling it.** The pad
layer had never been built into anything -- no pad layer in this repo
had -- and the first time it was driven from C it showed two:

* it passed **byte-numbered** I2C bit indices (7 and 6) into a core
  that indexes a 16-bit word, which put the NVRAM's two wires eight
  bits below where the chip has them. They are the same bits of the
  BYTE a 68000 reads at $B80030 and the wrong bits of the word.
* its read mux put **akiko.sv's catch-all first**, and that catch-all
  answers for the whole window by design (so a probe sees zero rather
  than a bus timeout) -- so `akiko_io` and `akiko_cd` behind it read
  zero for ever. A joypad button pressed and a joypad button released
  looked identical.

Both are fixed, and both say the same thing about this project: a
module nothing compiles is a module nothing checks.

**And two parameters are now known to be WRONG**, which is a
better state than unknown. Wiring these blocks into qemu-amiga put
them beside that emulator's own CD32 device, whose register map comes
from the Amiga emulator community's reverse engineering and is the
map a CD32 Kickstart actually uses:

| register | this project guessed | the map Kickstart uses |
| --- | --- | --- |
| INTREQ | `IO_INTREQ` = $26 | $04, and it is 32 bits |
| INTENA | `IO_INTENA` = $24 | $08, 32 bits |
| the joypad port | `IO_STATUS` = $20 | $20 (PBX), a serial shift port |

The widths differ as well as the addresses, so this is not a matter of
moving a parameter: `akiko_io.sv` has 16-bit registers with three
interrupt bits, and the part has 32-bit ones. Nothing here has been
changed to match, because fitting the RTL to an emulator's model is
inventing agreement rather than finding it -- but the parameters are
no longer a guess with nothing to check it against, and the next
person to work on this chip should start from that table.

Alongside the parameterised engines the core still **decodes the rest
of its range and reads it as zero**, so software probing for something
at an offset this project guessed wrong sees a chip with nothing
attached rather than a bus timeout. That is deliberate: a CD32 with no
drive boots to the "insert disc" animation, which is a useful state for
an FPGA build, whereas a bus timeout is a crash.

**`DRA(0)`.** No longer unused, and the argument came from the A1200's
bridge chip, which has the same pin for the same reason — see
[budgie.md](budgie.md#dra0-which-half-of-the-word-alice-is-talking-to),
where it is written out in full. In short: **Alice's chip RAM data bus
is sixteen bits** (DRD15..DRD0 on pins 83, 84 and 1..14 of her package,
and no DRD16..DRD31), **this memory is thirty-two** with four /CAS byte
lanes, and nineteen of her twenty word-address bits address a 2 MB
32-bit array. So every access of hers is **half a long word**, and
DRA(0) is which half.

Two consequences, and the second is why this matters: her cycle strobes
**two** lanes and not four, and her cycle to the **odd** word — the low
half, where her pins are *not*, since the schematic's bus index column
has her DRD15..DRD0 tapping DRD(31:0) at 31 down to 16 — needs this
chip to join the two halves of its own DRD bus in the direction of the
cycle.
All four lanes on a **write** would put her word in the half she
addressed *and* in the one beside it, so every blit and every disk
sector into chip RAM would destroy the neighbouring word. This core
strobed all four until the pin was understood.

`DRA(1)` and `BDRA(1)` are modelled as a buffered pair, the B prefix
meaning buffered as it does in `WE_`/`BWE_` on the same symbol.

**`_CPU`.** An input, driven by a 74F86 on the board; what its two XOR
inputs are needs net tracing the schematic's text layer does not
support. Accepted and not used.

**`_SCANEN`.** A manufacturing-test pin. This core has no scan chain
and an FPGA recreation does not need one.

## Open questions

1. **The I²C register's address and bit positions**, as above.
2. **Whether the C2P buffer is 32 pixels or more.** Eight longwords in,
   eight out is what everything found describes; a deeper buffer would
   let software pipeline, and nothing says there is one.
3. **Whether a read past plane 7 wraps or holds.** This core wraps, the
   counter being three bits.
4. **Whether the chunky-to-planar path has a mode bit** — a 24-bit or
   4-plane variant would be useful and there is no sign of one.
5. **Whether the identification register is writable**, and what it
   does if so. Reads only here.
6. **What `IOP_0` and `IOP_1` (99, 100) are.** They are on the sheet
   with the CD interface, so "I/O port" is the obvious reading, but
   two pins is a strange width for one and nothing says what they
   connect to.
7. **Which edge each serial group clocks on.** Implemented as the
   ordinary convention — shift on the falling edge, sample on the
   rising — and unverified. `IF_DIR` being Akiko's pin is what makes
   this chip the link's master, which is an inference from the pin
   existing at all.
8. **What the two XOR inputs behind `_CPU` are.**
9. **Whether the CD32 really has no CIA.** Two searches of the
   schematic say so and the pin set agrees; a schematic can be
   abridged. If it does have one, the ROM overlay is CIA-A's after all
   and `akiko_decode.sv` holds a bit that belongs elsewhere.
