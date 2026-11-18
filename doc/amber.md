# Amber 390538 — the A3000's display enhancer

Status: **done** — core, pads and the pin numbering — 31 checks, 22
mutations. Verified in simulation only.
`rtl/amber/amber.sv`.

Pads: `rtl/amber/amber_pins.sv` — the electrical layer **and the pin
numbering** (68 pins, from the A3000 Rev 9 schematic). See
[pads.md](pads.md).

A line doubler. The Amiga's native video is 15.75 kHz, which is
television timing, and no VGA monitor will take it; Amber shows every
line twice and turns it into 31.5 kHz. That is the whole idea, and it is
why an A3000 can be used with a PC monitor and an A2000 cannot.

What it costs is vertical resolution on interlaced modes; what it buys is
a picture that does not flicker at 50 Hz, which is the thing people
actually complained about.

## How it works

Two line buffers:

* one line of pixels goes into a buffer at the input rate;
* while the next line is going into the other buffer, the one just
  captured is read out **twice** at double the rate.

The arithmetic works out exactly, which is why there is no FIFO: an
input line of *L* pixels at rate *f* takes the same time as two output
lines of *L* pixels at rate 2*f*. The two sides cannot drift.

**It follows that successive lines must be the same length.** A line
that is suddenly longer than the one before it has its second copy cut
short by the next line arriving. That is a property of a line doubler
and not a defect — a real display's lines are all the same length — and
the testbench says so explicitly rather than avoiding the case.

## The line length is measured, not assumed

Amber sits behind Denise, and on an ECS machine the line length is
whatever BEAMCON0's HTOTAL says — see [agnus_ecs.md](agnus_ecs.md). So
the input side counts the pixels in each line and the output side uses
that count for the next one.

A doubler with 227 colour clocks built in works on a PAL machine, shears
the picture on an NTSC one, and says nothing at all about a programmable
mode. The testbench therefore sends 40-pixel lines, then 60-pixel lines,
and checks that both copies of the longer line are the longer length.

## The sync pulse is measured too

This is the part worth thinking about. A doubled line needs a sync pulse
of its own in front of the second copy, or the monitor sees one line of
twice the width instead of two lines — and the picture is half as tall
with every other line missing.

Where should it go? **Nowhere invented: at the same place in the line as
the input's sync**, because that is where the blanking is — the part of
the line with no picture in it. So the input side measures where the
sync starts and how long it lasts, in pixels, and the output side puts
one there in each copy. Nothing about the monitor's timing has to be
assumed, and a mode with a different blanking position works without
being told.

Three things the testbench pins down, each of which was a mutation that
had to be made to fail:

* the pulse is **exactly** where the input's was. Measuring its
  position from its last pixel rather than its first puts it three
  pixels late, which is a picture shifted sideways.
* it is the input's **length**, not "everything from here to the end of
  the line". The test line has a four-pixel back porch for this reason:
  with the sync at the very end of the line, a correctly bounded pulse
  and a missing upper bound are indistinguishable.
* a line with **no** sync in it produces none. Amber has nothing to
  double, and inventing a pulse would put one in the middle of the
  picture.

That last one falls out of the range test rather than needing a term of
its own — with the measured length at zero the window is empty. An
earlier version had an explicit `hs_len_q != 0` term, and the mutation
that removed it could not be made to fail, which is how dead logic
announces itself.

## Bypass

With `bypass` set the video goes straight through. That is not a
convenience: an ECS productivity mode is **already** 31 kHz, and
doubling it again would ask the monitor for 63 kHz.

## No registers

Amber has no software interface: it is wired into the video path and
told what to do by pins. Worth stating because every other chip in this
project is reached from the CPU and this one is not — there is nothing
for software to get wrong and nothing for a driver to set up.

## The vertical sync

Passed through. Doubling the lines does not change where a field begins,
and the monitor needs the frame rate it always had.

## What this is not

**A deinterlacer.** On an interlaced input this shows each field's lines
doubled, so the picture is stable but has the vertical resolution of one
field. Properly weaving two fields together needs a **field** buffer —
hundreds of lines, not two — and whether the real Amber has one is an
open question below. The flicker that people fitted flicker fixers to
remove is gone either way, which may be why nobody wrote it down.

**Scaling, filtering or line interpolation.** Each output line is an
exact copy of an input line.

## The line buffers are external, and there are two

The pin table settles something this doc used to call "a static RAM for
the line store": pins 20-31 are `R_D3..B_D0` and 32-43 are
`R_C3..B_C0` — twelve bits of buffer **D** and twelve of buffer **C** —
with three reset strobes at 13-15 (`N_RSTR_L`, `N_RSTW_C`,
`N_RSTW_D`: reset-read, reset-write-C, reset-write-D).

So the real chip drives **two external 12-bit line stores**, writing one
while it reads the other, which is the arrangement this core uses
internally.

**It drives them now.** The three strobes and both data buses are
emitted whether or not the stores are external — they cost nothing when
nobody is listening, and a replacement part has to drive the board's
buffers — and `EXTERNAL_BUFFERS` chooses where the pixels come *from*:
zero keeps them inside, which is right for an FPGA where each is one
block RAM, and non-zero reads the board's.

**There are no address pins, and that is the shape of the interface
rather than an omission.** The stores are addressed by counters the
strobes reset and the pixel clock advances — which is to say they are
FIFOs, write a line in and read it out twice. Three strobes rather than
four because two buffers are written alternately while only one is read
at a time: `N_RSTW_C` and `N_RSTW_D` at the start of each input line,
for whichever store that line is going into, and `N_RSTR_L` at the
start of each output **copy**. That last is what doubles the line, and
a core that reset the read address only once a line would show the
bottom half of it twice.

Which store takes the first line is a **choice** — nothing says which
the real chip calls C — and it is store D, because the bank flips on
the line start and the pixel arriving with it belongs to the new line.
The testbench pins it, because the board's two sets of pins stop being
interchangeable once the choice is made.

## What the video slot gives it, and expects back

Amber sits between Denise and the video output, so the *A4000/A3000
Hardware Developer Notes* chapter 14 — the Amiga video slot — is the
specification for both of its sides. The signals that matter here:

| | |
|---|---|
| analogue RGB | 0.7 V p-p each, 47 Ω terminated, on pins 7, 11 and 15 |
| digital RGBI | "the most significant bits of the 12 or 24 bit video", with intensity from "the middle bit of the Blue bits" |
| /HSYNC, /VSYNC | **bidirectional**, 47 Ω terminated, pins 22 and 26, active low |
| /CSYNC | the two combined, pin 14 |
| BLANK | its own pin, "A4000 and AA machines only" |
| /PIXELSW | colour 0 on a pixel-by-pixel basis — [Super Denise](denise_super.md)'s /ZD |
| Burst | the colourburst; a PAL card must multiply it by 1.25 |

Two of those change what this core is:

**The video is digital here and analogue there.** Amber's input and
output are both the twelve-bit digital video; the DAC is on the board.
So nothing in this core is analogue, and a doubled line is bit-exact.

**The sync pins are bidirectional**, which is not Amber's doing: that
is how a genlock drives Agnus's counters through ERSY — see
[agnus8367.md](agnus8367.md#ersy-letting-a-genlock-drive-the-counters).
It matters for a board with Amber in it because the doubler is in the
path between Denise's sync and the monitor's, and an external source
driving the Amiga's sync is upstream of both.

## Area, and what the figure means

`make area` reports this as about 74 000 cells and 24 651 flops, which
is nearly all of it the two line buffers: 2 × 1024 × 12 bits. On an FPGA
those are a block RAM each and cost no logic at all; the generic
synthesis used for the area figures has no RAM to map them to, so it
builds them out of flip-flops. The real figure for a build is "two block
RAMs and a few hundred cells".

`MAX_PIXELS` is 1024 by default, which covers super-hires (908 pixels on
a PAL line). A build that only needs lores can halve the buffers.

## Open questions

1. **Whether the real Amber weaves interlaced fields together** or
   doubles each field as this does — and **FIELD0-2 with it**. A field
   buffer is a lot of memory for 1990 and the A3000's board does not
   obviously have it, which suggests doubling; but that is an
   inference, not a source. The pin table shows **three** field signals
   where "which field is this" needs one, and nothing found says what
   the other two carry.

   This is **blocked, not unbuilt**, and the difference is the point:
   driving three pins on a presumption would tell the board's video
   output something about the field that is not true. The behaviour is
   small once the meaning is known.
2. **What the real chip does with the pixels under the inserted sync
   pulse.** This core keeps presenting the buffer; a monitor ignores
   them, so it may not matter at all.
3. ~~**Whether bypass is a pin, a jumper or automatic**~~ — **answered**:
   it is pin 65, `N_BYPASS`, active low. What drives it on the board is
   still open, and the productivity modes must not be doubled, so
   something has to decide.
4. **The A3000's "deinterlace" jumper**, and whether it reaches Amber or
   something else on the board.
5. **What MEM_SEL and N_SCNDBL_N_CSYNC do** (pins 66 and 67). The
   second has two names on one pin, which usually means a function that
   changed between revisions.
6. **Whether Amber passes /PIXELSW and the colourburst through** or the
   board routes them around it. The video slot has both and a doubler
   has nothing useful to do to either, but a doubled line's /PIXELSW
   would have to be doubled with it to stay useful to a genlock.
