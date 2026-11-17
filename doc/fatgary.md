# Fat Gary 390540 — the A3000/A4000 bus controller

Status: **core and pads** — 58 checks, 31 mutations, 130 cells / 10 flops.
Verified in simulation only. `rtl/fatgary/fatgary.sv`.

Pads: `rtl/fatgary/fatgary_pins.sv` — the electrical layer; the pin numbering
is absent. See [pads.md](pads.md).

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

1. **Where motherboard RAM and Zorro III space actually are.**
   `$07000000` for an A3000's RAM and `$10000000` for Zorro III are the
   commonly cited figures and the defaults here; an A4000 is usually
   given as `$08000000`. Nothing on hand states any of them
   authoritatively, so all three are parameters.
2. **The timeout period.** The real figure is in microseconds and
   nothing on hand states it. It only has to be long enough not to cut
   a slow Zorro card short and short enough that the machine does not
   appear to hang.
3. **TOENB's reset state.** Enabled here, reasoning from Kickstart's
   expansion scan needing it. Not confirmed.
4. **Whether `$DE0000` and `$DE0002`'s other bits are registers at
   all**, and what else lives in that page on an A4000.
5. **What decodes the A4000's IDE** at `$DD2020` — Fat Gary, or
   something on the motherboard.
