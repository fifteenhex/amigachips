# Fat Gary 390540 — the A3000/A4000 bus controller

Status: **done** — core, pads and the pin numbering — 84 checks, 47
mutations.
Verified in simulation only. `rtl/fatgary/fatgary.sv`.

Pads: `rtl/fatgary/fatgary_pins.sv` — the electrical layer **and the pin
numbering** (PLCC-84, all 84 read off the A3000 Rev 9 schematic's sheet
3). See [pads.md](pads.md).

Gary's job on a 32-bit machine, which turns out to be a different job.
On a 68000 every cycle is 16 bits wide and ends with /DTACK; on a 68030
the CPU asks for up to 32 bits and the slave has to say how wide it
actually is, cycle by cycle. Fat Gary answers for everything on the
motherboard: it decodes the address, says how wide the thing being
addressed is, and — if nothing answers at all — ends the cycle with
/BERR instead of letting the CPU hang.

## The port size is the interesting part

The 68030 takes the width of each cycle from two pins at the end of it:

| /DSACK1 | /DSACK0 | Meaning |
|---|---|---|
| 1 | 1 | not ready — insert wait states |
| 1 | 0 | 8-bit port |
| 0 | 1 | 16-bit port |
| 0 | 0 | 32-bit port |

The custom chips and the CIAs have no /DSACK pins at all — they were
designed for a 68000 — so something has to speak for them, and this is
it:

| Region | Width | Why |
|---|---|---|
| chip RAM | 16 | Agnus's bus is |
| slow RAM | 16 | it is the same bus |
| custom chips | 16 | the RGA bus is 16 bits |
| the CIAs | 8 | 6526-era parts |
| the clock | 8 | likewise |
| the A3000's SCSI | 8 | see [dmac.md](dmac.md) |
| Fat Gary's own registers | 8 | |
| ROM | 32 | these machines have a 32-bit ROM |
| motherboard RAM | 32 | |
| **Zorro II and III** | **nothing** | the card answers for itself |

Getting a width wrong does not fail cleanly: the CPU takes the first 8
or 16 bits of a 32-bit read as the whole thing and runs on with three
quarters of a longword invented. A core that answered 32-bit for a CIA
would read four CIA registers at once and get the value of one.

**Fat Gary stays quiet for the Zorro bus**, and that is exactly why a
Zorro access can time out and a motherboard access cannot.

## The bus timeout

What makes Kickstart's expansion scan possible: it reads an address, and
either a card answers or Gary says there is nothing there. With the
timeout off such an access hangs the machine, which is why `TOENB`
defaults to enabled here.

The timeout is **not** armed during DMA. While /BGACK is low the address
on the pins belongs to someone else, so Fat Gary neither decodes it nor
counts against it.

## The two registers

| Address | What |
|---|---|
| `$00DE0001` bit 7 | **TOENB** — bus timeout enable |
| `$00DE0002` bit 7 | the A3000's **hard rekick** flag |

The rekick flag is the one piece of this chip written down in a source
that can be read today: Linux's `arch/m68k/amiga/config.c` sets
`*(unsigned char *)0xde0002 |= 0x80` for `AMIGAHW_MAGIC_REKICK` on an
A3000, to force a cold reboot.

**They are decoded by exact address, not by page.** Ramsey's registers
are in the same `$00DE0000` page at `$DE0003` and `$DE0043`, and they
are Ramsey's — see [ramsey.md](ramsey.md). A page-wide decode here would
have the two chips answering each other's registers, which on real
hardware is two chips driving the bus at once.

**And the chip says when it is answering.** The register byte cannot:
TOENB clear and the rekick flag clear both read `$00`, which is also
what every address this chip does not own reads. The pad layer used to
qualify its one data pin with `gary_n` — the whole `$DE` page — on the
grounds that this was the only byte-wide register file behind that
select. It is not: **Ramsey's two registers are in the same page**, so
that pin was driven for somebody else's register. The core has a
`dout_oe` now, as Agnus, Denise and Paula do and for the same reason,
and the pad uses it. Found by wiring both chips into an emulator and
asking which one answers `$DE0002`.

**Only D7 is driven.** Each register is one bit at the top of its byte, so
the other seven lines are the undriven bus and read as ones: TOENB clear
reads `$7F` and set reads `$FF`, the rekick flag likewise. Measured on
Daniel's real A4000 (acct a7584bc, `decode.undecoded`, 29 Dec): a word read
of `$DE0000` is **`$FF7F`** -- `$DE0000` undriven (or written `$80`),
`$DE0001` with bit 7 clear, which is how Kickstart leaves them. The core
used to return `$00` and `$80`, so the glue made that `$FF00`.

**A read must not write.** R/W is the only thing that says which kind of
cycle this is, and during a read the data lines carry whatever the slave
is driving — so a chip that latched on every cycle would clear its own
registers the first time anything read them.

## The memory map, which is the published one

Swept page by page in the testbench rather than sampled, because every
failure mode of a decoder is off-by-one-page and looks like memory
corruption in one region rather than a machine that will not boot. The
testbench also checks that **exactly one** select is active at a time:
overlapping ranges pass every per-region check ever written, and on real
hardware they are two chips driving the bus at once.

| Range | What |
|---|---|
| `$000000`–`$1FFFFF` | chip RAM (2 MB) |
| `$200000`–`$9FFFFF` | Zorro II |
| `$A00000`–`$BEFFFF` | nothing |
| `$BF0000`–`$BFFFFF` | the CIAs |
| `$C00000`–`$D7FFFF` | slow ("ranger") RAM |
| `$D80000`–`$DBFFFF` | nothing — this is Gayle's window on an A600 |
| `$DC0000`–`$DCFFFF` | the clock |
| `$DD0000`–`$DDFFFF` | the A3000's SCSI |
| `$DE0000`–`$DEFFFF` | Fat Gary and Ramsey |
| `$DF0000`–`$DFFFFF` | the custom chips |
| `$E00000`–`$E7FFFF` | nothing |
| `$E80000`–`$EFFFFF` | autoconfig |
| `$F00000`–`$F7FFFF` | the extended ROM window |
| `$F80000`–`$FFFFFF` | Kickstart |

**The two CIAs share a page** and are told apart by A12 and A13 — which
is a 74LS32 on an A500 and is inside the chip here, because a 68030 has
the address lines to spare. Note that an access with **both** low
selects both at once, which is a real thing the hardware does and the
reason software uses `$BFE001` and `$BFD000` rather than `$BF0000`.

**The overlay** works as it does on an A500: with OVL set the ROM
appears over the bottom 512 KB, which is the only way a cold machine can
fetch a reset vector, and Kickstart clears it immediately. The bit lives
in CIA-A, so it arrives here as a pin. Note that chip RAM is *not*
selected in the overlaid region — if it were, two chips would answer.

## The local bus slot, and the FPU

Two selects that come from a document rather than from reasoning — the
*A4000/A3000 Hardware Developer Notes*, Part II, which is the local bus
(coprocessor) slot's specification.

**/RAMSLOT** is the local bus slot's memory window, §11.1:

> Local Bus Slot slaves are not autoconfigured like a Zorro III bus
> device, but instead are fixed in the address range from `$08000000` to
> `$0FFFFFFF`. The Local Bus Slot Controller, the Fat Gary chip,
> provides a decode of this space on the signal /RAMSLOT which is valid
> at address time.

"Valid at address time" is the part worth implementing carefully: it is
**not gated on /AS**, unlike every other select here, because a local
bus card uses it to start its own decode before the cycle is qualified.
That is the whole reason the signal exists rather than the card decoding
A31-A28 itself. It *is* gated on /BGACK, because during somebody else's
DMA the address on the pins is theirs.

The same section explains what the window is for: the OS expects
anything at `$08000000` to be memory, sizes it automatically and gives
it the highest priority in the system — which is why a card with
registers there must put them at least 512 KB above the base, where the
OS will ignore them.

**/FPUCS** is the FPU's chip select, §12.5: "a decode for the
Coprocessor Device 1, the FPU, generated by the Gary chip". A 68030
coprocessor access is CPU space (FC = 7) with the CPU space type in
A19-A16 and the coprocessor ID in A15-A13; type `$2` is a coprocessor
access and ID 1 is the FPU, by Motorola's convention rather than
Commodore's.

**The type field is load-bearing.** CPU space is also where interrupt
acknowledge cycles live (type `$F`), so an FPU select that only matched
FC = 7 and the ID would answer an interrupt acknowledge — a machine that
hangs on its first interrupt with an FPU fitted and works perfectly
without one. There is a check and a mutation for exactly that.

## The clocks, which are half of what this chip is

The A3000 Rev 9 schematic's symbol (sheet 3, U110) has **eleven clock
pins**, and that is the fact that makes Fat Gary load-bearing: a
machine whose Fat Gary has died has no timing at all, which is why it
looks dead rather than merely confused.

They are generated here now, divided from the crystal that `clk` stands
in for — the same arrangement Fat Agnus has on a 16-bit machine:

| | |
|---|---|
| 7M | the crystal over two |
| CCK | over four |
| CDAC | 7M shifted by half its period |
| CCKQ | the colour clock, a quarter late |
| E | **four 7M clocks high and six low** |

**E is the one with a shape rather than a rate.** The 68000's E clock
is "four 7M clocks high, six clocks low" (the *A4000/A3000 Hardware
Developer Notes* §4.2) — a ten-clock period that is deliberately
asymmetrical, because 6800-family peripherals want the long low phase
to settle in. A symmetrical divide by ten clocks the CIAs at the right
*rate* and violates their timing, which is the kind of fault that works
on the bench and fails on a cold morning. There is a mutation for it,
and another for the counter advancing on the crystal instead of on 7M
— which keeps the 4:6 shape and doubles the frequency, so the shape
alone does not pin it and the rate is checked separately.

**XCLK and XCLKEN** are the genlock's replacement clock and its enable.
This core reports the *selection* (`xclk_sel`) rather than switching a
clock, because on an FPGA that is a clock manager's job and not
logic's.

## What the pin table adds

Two more things change what a replacement would have to be:

* **there is ONE data pin**, D0 at 71. Fat Gary's registers are single
  bits on D0, where this core has an 8-bit port.
* **four byte strobes** — LLDS, LMDS, UMDS, UUDS (76-79) — which is how
  a 32-bit bus addresses bytes. This core emits none.

It also confirms `/RAMSLOT` (49) and `/FPU` (48) as real pins, which is
what this core calls `ramslot_n` and `fpucs_n` — added from the
Developer Notes and now seen on a board.

## What is not implemented

**Fat Gary does not see anyone else's /DSACK.** The real chip has its
/DSACK pins back as inputs, so it can tell an answered cycle from an
unanswered one; this core cannot, so in it *every* cycle in Zorro space
times out. That is a recorded gap and not a judgement about the
protocol: the input belongs in the pin wrapper, where the pad can be
bidirectional.

**DMA arbitration.** On an A3000 the Zorro III bus is Super Buster's and
the chip bus is Agnus's; what Fat Gary contributes is ending the cycle.

**The data bus buffers** are Bridgette's.

**The A4000's IDE at `$DD2020`** sits inside the page this decodes as
the SCSI page. Which chip decodes it on an A4000 is an open question
below.

## Open questions

1. **Where motherboard RAM actually is.** `$10000000` for Zorro III
   space is now confirmed — the *A4000/A3000 Hardware Developer Notes*
   Figure 1-1 maps Zorro III expansion space from `$10000000` up, with
   32-bit memory expansion space below it from `$08000000`, which is the
   local bus slot's window above. `$07000000` for the A3000's own
   motherboard RAM is still the commonly cited figure and nothing found
   states it, so it stays a parameter.
2. **The timeout period.** The real figure is in microseconds and
   nothing on hand states it. It only has to be long enough not to cut
   a slow Zorro card short and short enough that the machine does not
   appear to hang.
3. **TOENB's reset state.** Enabled here, reasoning from Kickstart's
   expansion scan needing it. Not confirmed.
4. **Whether `$DE0000` and `$DE0002`'s other bits are registers at
   all**, and what else lives in that page on an A4000. Sharpened by
   running the chip inside an emulator with Kickstart 3.1 on top of it
   and logging the page: **the ROM uses THREE bytes, not two**, and it
   uses them in this order, as single BYTE accesses (checked by
   allowing wider ones and watching), identically on an A3000 and an
   A4000:

   | | |
   |---|---|
   | `wr $DE0000 = $00` | nothing in either chip answers |
   | `wr $DE0001 = $00` | TOENB, as this core has it |
   | `rd $DE0002`, `wr $DE0002 = $00` | the rekick flag |
   | `wr $DE0000 = $80` | nothing answers |

   then Ramsey's version, and its control register written `$07` and
   read back. **The byte the ROM turns back ON at the end is `$DE0000`,
   and it never sets `$DE0001` again** — which is the shape a bus
   timeout enable has, and is evidence that TOENB is at `$DE0000` and
   this core has it one byte too high. It is not proof: the ROM never
   READS either byte, so nothing here distinguishes a register from a
   write to empty space. An earlier session's C model of this page put
   a timeout enable and its "it fired" status at `$DE0000` on the
   strength of watching `scsi.device` write a zero there before a
   silent probe, which fits the same story. **Not changed in the RTL on
   that**: moving a register on an inference is the kind of guess this
   project does not make, and the fix is a document or a board.

   The real A4000's `$FF7F` (see "Only D7 is driven") fits both placements:
   it is `$DE0000` undriven or bit 7 set, and `$DE0001` bit 7 clear, which
   is what Kickstart wrote to each. What would split them is a polarity
   (does a clear bit enable the timeout?) or a read of `$DE0001` after the
   ROM has written `$80` there. That the real machine bus-errors on
   undecoded space while `$DE0001` bit 7 is clear says either TOENB is at
   `$DE0000` or `$DE0001` bit 7 is active low. Still UNVERIFIED.
5. **What decodes the A4000's IDE** at `$DD2020` — Fat Gary, or
   something on the motherboard.
6. **Whether Fat Gary is affected by /WAIT.** The Developer Notes §11.1
   names Ramsey and Buster as the two chips whose decoding /WAIT
   disables, and says nothing about Gary; so this core has no /WAIT
   input, where [Ramsey](ramsey.md#sterm-and-the-caches-hold-off-on-wait)
   does. A cache holding off a cycle that Fat Gary is about to
   terminate with /DSACK would seem to need it.
7. **/BOSS and /EBCLR**, which the notes list as local bus arbitration
   signals — /BOSS being "a private /BGACK-equivalent to the 68030, used
   by a primary bus master to acquire the bus". Which chip drives them
   is not stated; neither is here.
