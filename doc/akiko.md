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

Two of the four are now modelled, in blocks of their own:

| | What | Checks | Mutations |
|---|---|---|---|
| `rtl/akiko/akiko_mem.sv` | the chip RAM controller: Alice's /CAS fanned out to four byte lanes, /RAS and /BWE passed on, the 32-bit data path | 33 | 20 |
| `rtl/akiko/akiko_io.sv` | the joypad buttons, the keyboard's two wires, /LED, /MUTE and the three interrupt lines | 38 | 21 |

29 cells / 0 flops and 77 cells / 10 flops respectively.

The memory controller is the job `rtl/budgie/budgie.sv` does on an
A1200, with one structural difference the pins show: there is **no
`RAS_0_` and no `RAS_1_`**, because a CD32 has one bank of 2 MB and no
trapdoor to add another, so /RAS passes through where Budgie splits
it. The lane rule is the same and is written out again rather than
shared — see [budgie.md](budgie.md) for the reasoning and
`akiko_mem.sv` for why the duplication is a decision.

**The selects are still not modelled**: `_RAMEN`, `_REGEN`, `_BLS`,
`_DBR`, `_ROMEN`, `_PUNT`, `_CPU` and `_SCANEN`. Three of the eight are
obvious from their names and the A1200's map, which the CD32 shares;
the other five are not, and a decode that got `_PUNT` or `_BLS` wrong
would be a chip that answered for somebody else's address range. So
the three are not done either, because doing three of eight and
calling the pin a decoder would be worse than the gap.

## The CD interface: still no specification, but no longer no evidence

Eleven pins, in three groups, on a sheet titled **SUBCODE/COMMAND
I/F**:

| Group | Pins | What it has to be |
|---|---|---|
| command | `IF_CLK` (76), `IF_DATA` (77), `IF_DIR` (78) | a **serial**, bidirectional link to the drive — a clock, one data wire, and a direction |
| subcode | `SUB_SCOR` (88), `SUB_CLK` (89), `SUB_DATA` (90), `SUB_WFCLK` (91) | the CD subcode stream: the subcode sync (SCOR), a bit clock, data and a frame/word clock |
| audio | `DA_BCLK` (59), `DA_LRCLK` (79), `DA_DATA` (82), `DA_C2PO` (83) | I²S out to the LC78835 16-bit DAC, plus the **C2 pointer** — the error flag that says this sample was unrecoverable |

What that settles, which is more than this file could say before:

* the command path is **three wires and serial**, not a parallel port
  — so whatever the register map turns out to be, it is a shift
  register and a direction bit, not a wide data path;
* **CD audio never touches the CPU.** It goes drive → Akiko → DAC. A
  recreation does not have to carry audio data through a register at
  all, and `_MUTE` is on the same package for the same reason;
* the subcode group is the standard CD subcode interface, and the
  audio group is standard I²S plus C2 — both of which are specified by
  the *drive and the DAC*, not by Commodore.

**So the gap has narrowed from "the interface" to "the register map".**
What `$B8xxxx` looks like to software — which register starts a
command, how status comes back, where the subcode lands — is what no
public document gives. The range is still decoded and reads zero, so a
build sees a chip with no drive attached.

The CD32 is an A1200 with a CD drive and this chip. Akiko does three
jobs this project set out to model: it converts chunky pixels to
bitplanes, it runs the CD-ROM drive, and it gives software two wires to
talk to a serial EEPROM with. Two of the three are here.

| | Address |
|---|---|
| identification | `$B80000`, reads `$C0FFEE00` |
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

### What is a parameter, and why

**Which register the two wires are in, and which bits of it.** The
offset `$30` and bits 7 (SDA) and 6 (SCL) are the commonly cited
values, and nothing on this machine states them from a source worth
citing — so they are parameters, `I2C_OFFSET`, `I2C_SDA_BIT` and
`I2C_SCL_BIT`, with those as defaults. The *behaviour* is what this
core is asserting; the address is a number to be corrected by anyone
with a CD32 and a logic analyser, in one place, without touching the
logic.

## The identification

`$B80000` reads **`$C0FFEE00`**. It is a joke and it is also the
documented way to detect a CD32, so it has to be exactly that value —
software that reads something else decides it is on an A1200 and uses
the software chunky-to-planar path, which works, slowly, and is
therefore a bug nobody reports as a bug.

Read as two word cycles like everything else here.

## What is not implemented

**The CD-ROM interface's register map.** The *pins* are known (above):
three wires of serial command, four of subcode, four of I²S audio. What
is not known is what those look like to software — and there is no
public specification of it: what exists was reverse engineered from the
CD32's own firmware by emulator authors, and is not documented anywhere
this project can cite. Writing registers from a guess would produce a
block that passes its own testbench and nothing else.

**The selects** — `_RAMEN`, `_REGEN`, `_BLS`, `_DBR`, `_ROMEN`,
`_PUNT`, `_CPU`, `_SCANEN` — for the reason above: three are guessable
and five are not, and a half-decode is worse than none.

**`DRA(0)`, `DRA(1)` and `BDRA(1)`.** Alice supplies the multiplexed
DRAM address and these three are Akiko's contribution to it. Not
guessable from the names; Budgie has the same gap with one pin where
this chip has three. A DRAM address line guessed wrong addresses the
wrong row, which is the most destructive kind of wrong this project
can be, so it is a gap and not an inference.

What the core does instead is **decode the range and read it as zero**,
so software probing for a drive sees a chip with nothing attached rather
than a bus timeout. That is a deliberate choice: a CD32 with no drive
boots to the "insert disc" animation, which is a useful state for an
FPGA build, whereas a bus timeout is a crash.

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
7. **Which edge each serial group clocks on**, and whether `IF_DIR`
   is driven by Akiko or by the drive. The pin table gives the wires,
   not their timing.
