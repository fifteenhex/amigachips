# Akiko 391563 — the CD32's extra chip

Status: **core and pads** — 24 checks, 22 mutations, 762 cells / 265 flops. Verified
in simulation only. `rtl/akiko/akiko.sv`.

Pads: `rtl/akiko/akiko_pins.sv` — the electrical layer, and **49 of the
160 pins** from the CD32 Rev 4 schematic (the symbol is drawn across
five sheets and one has been read). See [pads.md](pads.md).

**Akiko is also the CD32's I/O chip**, which the pin table makes plain
and nothing else here had said: `_FIRE_0`, `_FIRE_1`, `_KB_CLOCK`,
`_KB_DATA`, `_LED`, `_MUTE` and the three interrupt lines are all on
it, alongside the 68020 bus. A CD32 without Akiko has no joystick
buttons and no keyboard, not merely no CD and no chunky-to-planar.

The CD32 is an A1200 with a CD drive and this chip. Akiko does three
jobs: it converts chunky pixels to bitplanes, it runs the CD-ROM drive,
and it gives software two wires to talk to a serial EEPROM with. Two of
the three are here; the CD interface is a recorded gap and the reason
is a document, not effort.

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

**The CD-ROM interface.** Akiko carries the drive's command and data
path, and there is no public specification of it: what exists was
reverse engineered from the CD32's own firmware by emulator authors, and
is not documented anywhere this project can cite. Writing registers from
a guess would produce a block that passes its own testbench and nothing
else.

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
