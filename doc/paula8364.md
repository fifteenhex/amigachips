# 8364 Paula — ports, audio, UART, interrupts

Status: **work in progress.** One of five blocks is done.

| Block | What it is | Status |
|---|---|---|
| **Interrupt controller** | the whole machine's interrupt system: 14 sources, INTENA/INTREQ, the priority encoder, /IPL0–2 | **done** — 46 checks, 19 mutations, 215 cells / 33 flops |
| **Audio** | four DMA channels: the HRM state machine, period, length, volume, the mixer | **done** — 43 checks, 19 mutations, 2881 cells / 448 flops |
| Floppy | MFM encode and decode, word sync against DSKSYNC, disk DMA | — |
| UART | SERDAT/SERDATR/SERPER, the serial port proper | — |
| Pots | POTGO, the paddle counters, the mouse/joystick button inputs | — |

There is **no pin wrapper yet** and there will not be one until all five
blocks exist — Paula's pins are shared across the blocks (the data bus,
the RGA register-address bus from Agnus, the DMA request lines), so a
wrapper built around one block would have to be thrown away.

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

## What the rest of Paula needs

Notes for whoever picks this up, so the order is not re-derived.

**Audio** is four independent channels, each a small state machine:
AUDxLCH/AUDxLCL (the sample pointer), AUDxLEN (length in words),
AUDxPER (the period, counted in colour clocks), AUDxVOL (6-bit volume),
AUDxDAT (the word fetched by DMA). Each channel raises its AUDx
interrupt when it needs the pointer reloaded. The channels are
independently testable, which is why audio comes before the floppy.
Volume 64 is a special case. Period values below about 124 are faster
than DMA can supply and behave oddly on real hardware.

**Floppy** is the biggest single piece: an MFM bit stream in and out,
a word-sync comparator against DSKSYNC, the DSKLEN DMA engine with its
write-enable safety bit, and ADKCON's precompensation and word-sync
controls. It needs a model of a drive to test against, which is a
testbench of its own.

**UART** shares its interrupt bits with the rest of the chip (TBE and
RBF above) and needs SERPER's 9-bit mode. SERDATR's upper bits report
status, including the RBF mirror this block already exports.

**Pots** are two counters per port, started by POTGO and read through
POT0DAT/POT1DAT, plus the button inputs that POTGOR reads. Small, and
easy to get wrong in the direction of being unusable for paddles.
