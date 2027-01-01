# 8364 Paula — ports, audio, UART, interrupts

Status: **done** — core, pads and the pin numbering — all six blocks
done and wired together as a chip. Verified
in simulation only. Everything is here, audio modulation and the
floppy's MFM write precompensation included; what is recorded below is
a handful of open questions rather than missing behaviour.

Pads: `rtl/paula8364/paula8364_pins.sv` — the electrical layer **and the
pin numbering**, from the Hardware Reference Manual's Appendix J. See
[pads.md](pads.md).

| Block | What it is | Status |
|---|---|---|
| **Interrupt controller** | the whole machine's interrupt system: 14 sources, INTENA/INTREQ, the priority encoder, /IPL0–2 | **done** — 50 checks, 20 mutations, 222 cells / 33 flops |
| **Audio** | four DMA channels: the HRM state machine, period, length, volume, the mixer | **done** — 58 checks, 29 mutations, 2958 cells / 451 flops |
| **Floppy** | the bit shifter, the sync comparator, the DMA engine, ADKCON | **done** — 51 checks, 24 mutations, 482 cells / 102 flops |
| **UART** | SERDAT/SERDATR/SERPER, the serial port | **done** — 29 checks, 18 mutations, 592 cells / 112 flops |
| **Pots** | POTGO, the paddle counters, the extra button inputs | **done** — 35 checks, 11 mutations, 198 cells / 44 flops |
| **DMAL** | the five DMA requests multiplexed onto one pin, by slot | **done** — 21 checks, 12 mutations, 47 cells / 9 flops |
| **the chip** | `paula8364.sv`: the six wired together | **done** — 37 checks, 22 mutations, 4480 cells / 751 flops |

## DMAL: five requests on one pin

Appendix J gives Paula **one** DMA request pin — 12, "DMA request line",
an output — and Paula has five things that ask for DMA: four audio
channels and the disk. So they are multiplexed, and
`rtl/paula8364/paula_dmal.sv` is the multiplexer.

**How is inferred, and the reasoning matters more than the result**,
because the obvious implementation is wrong. Agnus services a *fixed
slot per channel* — audio channel 2 is fetched in channel 2's slot and
nowhere else — and it samples *one wire*. So Paula has to present that
channel's request during that channel's slot. An OR of the five would
have Agnus fetch for channel 0 when channel 3 was the one asking; and
because the four channels have different periods, the symptom is not
silence but one channel playing another's samples at the wrong rate,
intermittently, depending on which periods coincide.

Which means Paula counts the line, and it can: **STRHOR** marks the end
of one and CCK is the colour clock. That is the only reason this chip
needs a horizontal strobe beyond the pot counters — and it is why STRHOR
also *clears* each audio channel's request. One request per channel per
line, one slot per channel per line.

|                     | Slots          |
| ------------------- | -------------- |
| the disk            | 9, 11, 13      |
| audio channels 0..3 | 15, 17, 19, 21 |

**The positions are parameters and must match Agnus's.** They are the
chipset's numbers rather than either chip's, and
[agnus8367.md](agnus8367.md#dma-time-slots) explains why they cannot be
pinned down from the manual: the positions are given only in Figure 6-9,
which is an image, and published numbers disagree about where the
horizontal counter starts. Every dedicated slot is on an **odd** colour
clock: the parity of lores bitplanes 1-4, which leaves the even ones for
the copper (the sources are in agnus8367.md; until 25 Dec 2026 they were
on even clocks, 8-12 and 14-20, which put the copper on planes 1-4's
parity).

It is a block of its own because the slot alignment can be driven
exhaustively there — all five requests at once, which is the case an OR
passes — and cannot be from the chip level, where an audio channel asks
once per line and the disk once per word.

## Audio modulation

A channel can drive the **period** or the **volume** of the next channel
up instead of making a sound of its own. That is what ADKCON's low byte
is for, and it is how an Amiga does vibrato, tremolo and sweeps without
the CPU touching a register: channel *n*'s sample data is written into
channel *n+1*'s AUDxPER or AUDxVOL as it arrives.

| Bit | | |
|---|---|---|
| 7 | USE3PN | channel 3 modulating "channel 4", so nothing |
| 6 | USE2P3 | channel 2 drives channel 3's period |
| 5 | USE1P2 | |
| 4 | USE0P1 | |
| 3 | USE3VN | likewise nothing |
| 2 | USE2V3 | channel 2 drives channel 3's volume |
| 1 | USE1V2 | |
| 0 | USE0V1 | |

**The modulating channel makes no sound.** Its DMA and its interrupt
carry on exactly as before — it has to keep fetching, its own period is
the rate at which the modulation is applied, and software needs the
interrupt to queue the next block of values — but it is taken out of the
mixer. A core that left it in would add a buzz to anything using
modulation, which is the sound of raw period values played as a
waveform.

**With both bits set for a pair the words alternate**: period, then
volume, then period again. The phase resets when the channel restarts,
which is the only sync point there is.

UNVERIFIED: that the period comes first. The Hardware Reference Manual
says the two are used alternately and this is the order it implies; a
core with the phase the other way round would play a tremolo as a
vibrato and vice versa, so it is worth settling against hardware.

### The chip level

`paula8364.sv` is more than a container, because three signals cross
between blocks and nothing else would join them up:

* **ADKCON** lives in the floppy block (most of its bits are disk
  controls) but bit 11 is the UART's break and bits 7..0 are the audio
  modulation. It is exported and fanned out at the top, which is the
  only reason those three blocks agree about it.
* **RBF** is INTREQ bit 11, and the UART reports it in SERDATR bit 14.
  The UART does not own the flag — clearing the interrupt clears it — so
  the interrupt controller exports a mirror.
* **every block's interrupt** lands in the interrupt controller, which
  is the only route to the CPU.

The read bus ORs each block's output together, which is a mux only
while no two blocks answer the same address. `tb_paula8364` checks that
directly rather than assuming it: it sweeps all 256 RGA addresses and
requires at most a handful to answer, and it cross-checks that each
readable register is not polluted by another block's value.

The pad layer is `rtl/paula8364/paula8364_pins.sv`. Paula's real
interface is the RGA register-address bus from Agnus plus a shared
16-bit data bus and the DMA request lines; the wrapper carries the bus
driver, the four bidirectional pot pins and the three /IPL lines, and
leaves the DMA handshake as the core's own pairs — which pins those are
is in the pinout document. Building it is what gave Paula its
`dout_oe`: see [pads.md](pads.md).

Paula is unchanged from OCS through AGA, so this one chip covers every
Amiga ever made.

## Audio

Four channels. Each is a small DMA engine and a two-byte shift-out:
Agnus fetches a 16-bit word into AUDxDAT, and the channel plays its
high byte then its low byte, each for AUDxPER colour clocks, scaled by
AUDxVOL. After AUDxLEN words it raises its interrupt and starts again.

AUDxLCH/AUDxLCL — the sample pointer — are deliberately **not** here.
Every DMA pointer in the machine lives in Agnus; a channel asks for a
word with `dma_req` and asks for the pointer to be reloaded with
`dma_special`.

| Offset | Name | Notes |
|---|---|---|
| `$x4` | AUDxLEN | length in **words**, not bytes |
| `$x6` | AUDxPER | colour clocks per sample; each byte is held exactly this many |
| `$x8` | AUDxVOL | 0..64 — see below |
| `$xA` | AUDxDAT | the data word, written by DMA or by the CPU |

Channel 0 is at `$DFF0A0` and the channels are 16 bytes apart.

The state machine is the Hardware Reference Manual's audio state
diagram, and the state encodings are kept as the Gray code the real
machine uses rather than a tidy 0,1,2,3,4 — so a logic analyser trace
from a real Paula can be compared against this directly.

Four things here are easy to get wrong, all of which still make a
noise, which is why each is tested on its output values rather than on
"something moved":

* **The first word after DMA is switched on is thrown away.** It is
  fetched only so Agnus reloads the pointer from AUDxLCH/LCL. A channel
  that played it would emit one word of whatever preceded the sample in
  memory at the start of every note.
* **The high byte plays first.** Backwards, this is a sample with its
  byte pairs swapped — noise at the right pitch and the right length.
* **AUDxVOL is 7 bits and 64 means full scale.** Bit 6 saturates the
  6-bit field. A core that masked AUDxVOL to six bits would make every
  channel set to maximum volume — which is most of them — play
  silently.
* **Channels 0 and 3 are LEFT, 1 and 2 are RIGHT.** Not a choice anyone
  made for sound reasons; it is how the pins came out, and it is why
  Amiga music modules are written with the voices in that order. Get it
  wrong and it still sounds correct in mono.

With DMA off, a write to AUDxDAT plays that one word and the interrupt
asks for the next. That is how the boot beep and a good deal of early
software make sound.

minimig's channel carries a `silence` workaround for repeat lengths of
0 or 1, added by a later contributor rather than present in the die. It
is not reproduced here: real hardware with AUDxLEN of 1 plays a
one-word loop, and AUDxLEN of 0 means 65536 words.

## Audio, in an emulator

The four channels are wired into qemu-amiga through
`rtlbridge/amigachips_paulaaudio.h`, and the host plays Agnus's part:
there is no memory port on this block, so a channel raises its DMA
request and the word arrives as a write to AUDxDAT, with `dma_special`
asking for the pointer to be reloaded. The emulator advances the model
from its audio callback — one output frame is
3546895/44100 ≈ 80 colour clocks — and reads `left` and `right` off
the pins.

**What a second of sound costs was measured**: `test_paulaaudio.c`
runs four channels at the fastest period the hardware allows for a
second of colour clocks and times it at about **580 ms**, which is
58% of a core while something is making a noise and nothing at all
while it is not. Half of that saving is one line in the shim: every
use of `cck` in this block is a LEVEL, never an edge, so the enable
can be held high and every clock is a colour clock — the same
sequence of states for a quarter of the work the testbench does.

The CD32's boot chime comes out of it, which is the end-to-end test:
`audio.device` hand-feeds one word with the channel's DMA off and
relies on the AUDx interrupt — the state machine's, not a timer's —
to switch DMA on race-free.

## The interrupt controller

Every interrupt in an Amiga arrives here and leaves as three pins.
Paula collects fourteen sources, masks them, encodes the highest pending
one into a 68000 interrupt level and drives /IPL0–/IPL2. Nothing else in
the machine does any part of that: the two CIAs each have their own
/IRQ, but those are two of the fourteen inputs here, not a route to the
CPU.

### Registers

Byte offsets in the custom chip space at `$DFF000`. The RGA bus carries
address bits 8..1, which is what the `addr` port takes.

| Offset | Name | Access |
|---|---|---|
| `$01C` | INTENAR | read — the enable register |
| `$01E` | INTREQR | read — the request register |
| `$09A` | INTENA | write — set or clear enable bits |
| `$09C` | INTREQ | write — set or clear request bits |

Both writes use the chipset's usual convention: **bit 15 is SET/CLR.**
Written with bit 15 set, the 1 bits in 14..0 are set; written with it
clear, they are cleared. Bits written as 0 are untouched either way, so
software never has to read-modify-write. Bit 15 itself is not a stored
bit and reads back 0.

### The bits and their 68000 levels

| Bit | Name | Source | Level |
|---|---|---|---|
| 0 | TBE | serial transmit buffer empty | 1 |
| 1 | DSKBLK | disk DMA block finished | 1 |
| 2 | SOFT | software only — nothing drives it | 1 |
| 3 | PORTS | CIA-A /IRQ: keyboard, mouse buttons, parallel port | 2 |
| 4 | COPER | the copper, by writing INTREQ itself | 3 |
| 5 | VERTB | start of vertical blank, from Agnus | 3 |
| 6 | BLIT | blitter finished, from Agnus | 3 |
| 7–10 | AUD0–AUD3 | each audio channel wants more data | 4 |
| 11 | RBF | serial receive buffer full | 5 |
| 12 | DSKSYN | disk data matched DSKSYNC | 5 |
| 13 | EXTER | CIA-B /IRQ: the external interrupt | 6 |
| 14 | INTEN | master enable in INTENA; an undocumented request bit in INTREQ | 6 |

Cross-checked against minimig's `paula_intcontroller.v`, whose priority
table agrees bit for bit. The testbench checks all fifteen bits
individually and all 105 pairs for highest-wins, so the grouping is
verified exhaustively rather than sampled.

### Two behaviours software depends on

**INTEN gates the pins, not the latching.** With the master enable
clear, nothing reaches the CPU however the individual bits are set — but
requests still latch in INTREQ. That is what `Disable()` relies on: an
interrupt that happens while interrupts are off is serviced the moment
they come back on, rather than lost. A core that gated the request
register instead would lose most interrupts, since being inside
`Disable()` is exactly when they tend to arrive.

**Level-held sources cannot be cleared while asserted.** PORTS, BLIT and
EXTER are driven by a *level* — a CIA holds its /IRQ low until its ICR is
read — and the sources are OR'd into INTREQ continuously, after any
write has been applied. So clearing PORTS in INTREQ while CIA-A still
has an interrupt pending does nothing: the bit is set again on the next
clock.

This is why an Amiga interrupt handler must clear the CIA **first** and
INTREQ **second**. A core that latched these on an edge instead would
let software get away with the wrong order, and then behave differently
from a real machine — which is the worst kind of difference, because the
software that depends on it works until it meets real hardware.

The same ordering is what stops a clearing write losing a source that
arrives in the same cycle.

## Open questions

0. **The disk bit-cell rate.** `paula_floppy` counts colour clocks per
   bit cell, with 7 for ADKCON FAST (2 us) and 14 for slow (4 us) —
   the nearest integers to the cell times at 3.546895 MHz, not a figure
   transcribed from anywhere. They are module parameters so a number
   measured from hardware can replace them without touching the logic.

1. **Bit 14 of INTREQ.** Documented nowhere; minimig calls it the
   "undocumented interrupt" and gives it level 6, which is what is
   implemented. Whether a real Paula latches it, and whether it really
   encodes as level 6, is unverified.
2. **Whether /IPL should be registered.** It is registered here, so the
   three pins never show an intermediate level while the encoder
   settles — the 68000 samples /IPL asynchronously and latches it across
   two clocks, so a glitch to a higher level between two valid ones
   could be taken as a real interrupt at a level nothing is pending for.
   minimig also registers it. Whether the real die does, or is
   combinational with matched delays, is unknown.
3. **What happens to a read of a write-only address.** INTENA and INTREQ
   read as zero here. minimig returns `$FFFF` for them, which is an
   artefact of its OR-based read multiplexer rather than a claim about
   the chip. On real hardware a read of a write-only custom register
   returns whatever the bus happens to be holding, which is not
   something to reproduce deliberately.

## The serial port

| Offset | Name | Access |
|---|---|---|
| `$018` | SERDATR | read — status and the received word |
| `$030` | SERDAT | write — the word to transmit |
| `$032` | SERPER | write — bit 15 LONG (9 data bits), bits 14..0 period |

One bit every `SERPER[14:0] + 1` colour clocks, so on a PAL machine
3546895 / (SERPER+1) bits per second. That is why Amiga baud rates are
the odd numbers they are, and why a PAL machine and an NTSC one
disagree about what 9600 baud is.

SERDATR: bit 15 OVRUN, 14 RBF, 13 TBE, 12 TSRE, 11 RXD (the live pin),
bits 8..0 the received word.

**The transmitter's stop bit is software's job.** This is the part most
likely to be got wrong by anyone implementing from the register names
alone. SERDAT is not "the byte to send": the shift register shifts
*right* and transmission ends when it reads zero, so the stop bit is
whatever highest set bit software put there. To send 8-bit data you
write `$100 | byte`. A core that counted bits instead would accept a
bare byte and work — and would then disagree with the real chip for
every program that appends the stop bit properly. The testbench sends
both ways and requires the frames to differ.

**A frame is ten bit times for a nine-bit SERDAT.** A start bit, then the
word shifted out until it reads zero: TSRE sets when the highest set bit
(the stop bit) has been sent, not a bit time later. A real A4000 measures
10.1 bit times start-to-TSRE for `$100 | byte` (acct `uart.frame`); the
core used to spend one more bit on the empty register.

RBF comes from the interrupt controller, not from here: it is INTREQ
bit 11, which is why `paula_int` exports `rbf_mirror`. The flag is
cleared by clearing the interrupt, not by reading SERDATR.

The receiver samples each bit in the **middle** of its bit, which is
1.5 bit periods into the frame less the two colour clocks the RXD
synchroniser takes to notice the start bit. Sampling at the bit
boundary works perfectly against a matched sender and has no margin at
all against a real one, so the testbench sends at ±4% too.

## The serial port, in an emulator

The UART is wired into qemu-amiga through `rtlbridge/amigachips_paulauart.h`,
and the shim there is **the other end of the cable**: it frames the bits
coming off TXD into bytes and serialises bytes back onto RXD, taking its
bit period from the same SERPER the chip uses — which is what a
null-modem cable with both ends set the same amounts to, and is more
honest than a host deciding for itself where the bits are.

Two things a host gets wrong, and a third that is this interface's own:

* **the stop bit is software's** — SERDAT is not "the byte to send", and
  a host that strips the `$100` leaves the transmitter stopping as soon
  as the last 1 bit has gone;
* **RBF is the interrupt controller's**, so SERDATR bit 14 has to be fed
  back in from `paula_int`;
* and **nothing moves without colour clocks**, so the shim reports
  whether anything is in flight and consumes no time at all when the
  port is idle. A serial port nobody is using costs its host nothing,
  which matters when the alternative is three and a half million
  evaluations a second.

## The pots

| Offset | Name | Access |
|---|---|---|
| `$012` | POT0DAT | read — port 0: high byte Y, low byte X |
| `$014` | POT1DAT | read — port 1 |
| `$016` | POTGOR | read — pin states and the output enables |
| `$034` | POTGO | write — output enables, output data, START |

POTGO/POTGOR bit layout: `15 OUTRY 14 DATRY`, `13 OUTRX 12 DATRX`,
`11 OUTLY 10 DATLY`, `9 OUTLX 8 DATLX`, and bit 0 START.

Almost nothing used paddles. Almost everything uses these pins as the
**extra mouse buttons**: on a standard Amiga mouse the right button is
port 0's Y pin and the middle button is port 0's X pin, read through
POTGOR. (The left button is not here at all — it is CIA-A PA6.) So the
plain-input path matters far more than the counters, and the failure
mode is a right button that never works, or one that reads as
permanently pressed because the OUT bits were confused with the DAT
bits. **On a POTGOR read the OUT bits read back what was written and
the DAT bits read the pins.**

The counters increment once per scanline while their pin reads low,
which is why a full-scale reading takes most of a frame, and they
saturate at 255 rather than wrapping — see the open questions.

## The floppy

The biggest single piece in the chip: a bit stream in and out, a
word-sync comparator against DSKSYNC, the DSKLEN DMA engine with its
write-enable safety bit, and ADKCON's sync and precompensation
controls. Registers: DSKBYTR (`$01A`, read), DSKDAT (`$026`), DSKLEN
(`$024`), DSKSYNC (`$07E`), ADKCON (`$09E`), with DSKPTH/DSKPTL in
Agnus like every other pointer.

**There is no MFM encoder or decoder here, and that is not a gap**:
there is none in the chip either. Paula is a shift register with a
comparator on it — the MFM encoding and decoding are done by the CPU, in
software, which is why an Amiga can read other machines' disk formats
at all and why `trackdisk.device` is as large as it is.

**DSKLEN's write-enable bit must be written twice** to arm a write. That
is a deliberate safety interlock against a stray write erasing a disk,
and a recreation that armed on one write would be dangerous in a way no
test would notice.

**ADKCON bit 10 (WORDSYNC)** makes DMA wait for a DSKSYNC match before
storing anything, which is how a track is read without knowing where
the index was. The sync word itself is **not** stored and the word
boundary restarts after it, so the first word in memory is the one
following the sync.

**A restart waits for its own sync, whatever the last block left
armed.** DSKLEN's bit 15 stays set when a block finishes, so a loader
that retries by writing DSKLEN twice again, with no write that switches
the DMA off in between, starts its next block with the interlock already
satisfied; the sync word the last block found was then taken as the new
one's and the block began at once, wherever the head was. Golden Axe's
loader does that (eight-word header reads, one sector after another,
until the sector before the gap; then a 6000-word read that has to begin
at sector 0): the eight-word reads came back
five lines apart instead of a sector apart, the big read began inside the
last sector, and the CPU, scanning for the next `$4489` with no bound,
ran out of the buffer and on through memory. acct's
`disk.restart.order` switches the DMA off after every block, so it never
saw it. Every write with bit 15 set clears the sync state now (WinUAE:
every `DISK_start` clears `dma_enable` when WORDSYNC is on); the
testbench restarts a finished block and demands that nothing is stored
until a sync that came after it, and a mutation puts the old condition
back.

**A sync word INSIDE the data is still data.** Storing and syncing used
to be one branch here — a word that matched DSKSYNC took the
comparator's branch and so was never stored, whether or not the sync had
been found long before. Every AmigaDOS sector begins with the sync word
**twice**, so the second one was swallowed and every sector came out a
word short of where `trackdisk.device` expects it: a checksum error on
every sector of every disk. No test that sent ONE sync word could see
it, and none did. Found by booting Workbench off a floppy through this
chip in an emulator and watching the ROM re-read the same track for
ever.

**And the write path was a word late and a word short.** The shifter
was loaded from DSKDAT only at a cell boundary and the length counted
words FETCHED, so the first sixteen cells of every track written were
whatever the shifter held, every word reached the disk a word-time after
it should, and the last one never reached it at all — the length had run
out and the write gate had shut over the top of it. The fix is in three
parts, each of which a mutation now puts back: the block is **primed**
(a write fetches one word before anything is shifted, and the arrival of
that word loads the shifter and asks for the next), the length counts
**words put on the wire**, and the **cell restarts with the data** —
because Agnus answers in the disk slot, at a fixed point in the scan
line, so the first word lands wherever in a cell that falls, and the
remainder of that cell is a runt pulse with a bit of the first word
missing. The testbench now writes a block at every DMA latency in a
cell, which is what found the last of the three.

**And a write could not keep up with Agnus.** Her disk slots are three
together at the start of each line, so a request waits up to a line,
64 us, and a word is on the wire for 32. With one word in DSKDAT behind
the shifter the next word was late half the time, and a late word is the
last one again: written through the A4000 card testbench (the first time
anything here wrote a floppy end to end) a track came out with words
doubled. Four words now queue behind the shifter and the request is kept
up until they do, and **nothing is counted as a word sent or put on
`WRDATA` until the first word has arrived**: before, the cells counted
while the first word was a line away ended the block a word early, and
the shifter's leftovers went out in front of the data. A queue that does
run dry sends the last word again. The testbench writes forty words
through Agnus's slots from five places in the line, three words after
thirty-two different read lengths, a starved block and a restarted one;
eight mutations put each part back.

**DSKSYNC resets to `$4489`**, which is the standard Amiga sync word —
and the testbench's filler data avoids patterns that contain it, because
`$1111`/`$2222` filler contains `$4489` nine bits early and a sync
comparator looking at a sliding window finds it there. That is also why
`$4489` was chosen: as an MFM pattern it cannot occur in encoded data,
and real tracks carry `$AAAA` gaps around it.

### What is not implemented

~~**MFM precompensation** (ADKCON bits 14..13)~~ — **implemented**, in
`rtl/paula8364/paula_precomp.sv`. 20 checks, 15 mutations, 54 cells /
12 flops.

This was a gap for a long time with a reason that was half right: "it
is a sub-bit-cell analogue timing adjustment, so it has no digital
behaviour to model". The first half is true; the second does not
follow. A recreation runs on a core clock far faster than a bit cell,
so a fraction of a cell is a whole number of clocks — quantised, but
expressible.

**What peak shift is.** Two magnetic transitions written close together
repel each other, so on read-back each appears further from its
neighbour than it was written. The cells are closest on the inner
tracks, where the same bit count goes round a shorter circumference —
which is why ADKCON has four amounts rather than one. The compensation
is to displace each transition the other way: one with a close
neighbour *after* it is written early, one with a close neighbour
*before* it is written late, and one with neighbours either side or
neither is written where it belongs, because the two pulls cancel.

That last case is most of a track, and it is the one the mutation suite
guards hardest: a compensator that shifted it would make the common
case worse while fixing the rare one.

**It is off by default.** `PRECOMP_CLOCKS` is zero, which puts the raw
bit stream on the pin — what an emulated drive wants. Non-zero builds
the compensator, for a recreation writing to real media.

**What is inferred**, because it matters here more than usual:

* the three-cell rule above is the **general** MFM one, from how peak
  shift works and from disk-controller literature of the era, not
  Commodore's own. Whether Paula looks at a wider window is not in any
  document on hand.
* the four amounts are commonly quoted as 0, 140, 280 and 560 ns. They
  are **parameters**, in core clocks, because those figures are not
  from a citable document and because the conversion depends on the
  clock the recreation runs at.
* one bit cell of latency is unavoidable rather than chosen: the rule
  needs the next cell to decide where to put this one.

### The read queue

A disk word is stored in one of Agnus's three disk slots, which sit
together near the start of the line, so a word can wait most of a line --
two more words' worth of cells at 2 us. `dma_dout` used to be the live
shifter, which wrote a word slid along by the cells that arrived while it
waited, and a single holding register would lose a word whenever two came
between slots. It is a four-word queue now, never holding more than the
block still wants; `tb_paula_floppy.cpp` answers 3 to 40 cells late.

## Open questions about the floppy

1. **Whether the matched sync word should be stored.** It is not here,
   which is the common reading; some documentation implies the word
   after the match is the second of a `$4489` pair, which amounts to
   the same thing for a standard track and not for a hand-made one.
2. **The precompensation amounts**, and the width of the window the
   real part looks at — as above. Both are parameters, and both are
   settled by a scope on a real Paula rather than by more RTL.
