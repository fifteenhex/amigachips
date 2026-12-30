# Picasso IV (Zorro III)

Village Tronic's 1996 RTG card: a Cirrus Logic CL-GD5446 behind a
Zorro III-to-PCI bridge of the board's own, 4 Mbytes of display memory,
a flash ROM with the firmware, and a flicker fixer for the Amiga's own
video. The chip is a catalogue part and lives in retrochips
(`retrochips/rtl/gd5446`, GPL-2.0-or-later, compiled from the submodule
in place: `retrochips/doc/gd5446.md`). This file and
`rtl/picasso4/picasso4.sv` are the board: everything Village Tronic put
around the chip that software can see.

**Why it is here and not in retrochips.** The board exists once, on one
machine family; retrochips takes parts anyone could buy. And the thing
that links a chip library -- qemu-amiga -- links exactly one, this one,
so the card model that qemu-amiga's Zorro bus device drives has to be in
`libamigachips.a`. The A2091 build of the DMAC set the precedent: a Zorro
card built from the chips here.

**Why not a smol68k machine block.** smol68k's `rtl/a4000` is the
machine: the motherboard's clocks, the chipset's wiring, the slots. A
card is not the machine; it is something a machine is given, and a
machine-level block would make the A4000 the only machine that could
have one.

**Sources, honestly.** Nothing describes the bridge. What is known and
where from:

| Fact                                                                   | Source                                                                                              |
| ---------------------------------------------------------------------- | --------------------------------------------------------------------------------------------------- |
| manufacturer 2167 (0877h), product 24 (18h) for the Zorro III board; 21-23 (15h-17h) for the Zorro II RAM1/RAM2/REG boards | Linux `include/uapi/linux/zorro_ids.h` (the only list of Amiga board IDs there is) |
| 32 Mbytes, the VGA registers at +600000h, 4 Mbytes of frame buffer at +1000000h, +2000000h on a 64-Mbyte board | Linux `drivers/video/fbdev/cirrusfb.c`, `zcl_picasso4_z3` and `cirrusfb_zorro_register`   |
| the chip is a CL-GD5446, the VGA registers are byte accessed, the DAC is written R, G, B | cirrusfb: `BT_PICASSO4` is `PCI_DEVICE_ID_CIRRUS_5446`; `vga_w` is a byte write; `WClut`           |
| a 16-bit write to 3C4h carries the index in the high byte              | Picasso96's `CirrusGD5446.chip` (`move.w #$0612,$3C4(a0)`: SR6 = 12h, the key; sixty more like it) |
| the AutoConfig protocol (nybbles, inversion, 44h/48h/4Ch)               | Zorro III Bus Specification 1.10, `doc/zorro.md`                                                    |
| the bank byte at +0, the flash below 400000h, the PCI configuration windows at +400800h and +401000h, the MMIO window at +200000h, the second frame-buffer alias at +800000h, the flicker-fixer bytes at +404h/406h/408h, the byte lane rules | WinUAE `gfxboard.cpp` (GPL; read, nothing copied): **unverified** |

A thing read out of an emulator is a fact about the emulator. Every row
marked unverified above is modelled because Picasso96's own driver works
against WinUAE's reading of the board, and it is marked so a board on a
bench can settle it.

## The AutoConfig board

| Field           | Value                                                                                      |
| --------------- | ------------------------------------------------------------------------------------------ |
| er_Type         | 81h: Zorro III, 32 Mbytes (extended size code 1); 91h with a loaded flash (diag ROM valid) |
| er_Product      | 18h                                                                                        |
| er_Flags        | 30h: Zorro III, extended size table, logical size = physical                               |
| er_Manufacturer | 0877h                                                                                      |
| er_SerialNumber | 0                                                                                          |
| er_InitDiagVec  | 0200h with a loaded flash (WinUAE copies the ROM loader there; unverified); 0 otherwise    |

The configuration space is answered while `cfgin` is asserted and the
board is neither configured nor shut up: logical byte N's high nybble at
N*4 (bits 7:4), its low nybble at N*4 + 100h, every byte but er_Type
inverted. A word to 44h commits the base from bits 31:16 (bits 31:25 are
all a 32-Mbyte board keeps); a byte to 48h then a byte to 44h is the
Zorro II form; 4Ch shuts the board up. `cfgout` passes the chain on in
either case.

Without a flash the diag ROM is not claimed; with one the firmware is
the flash's -- **but only while the input `diag_valid` is set**. A
flash that the host loads at run time is all FFh until it is loaded,
and claiming the diag ROM then would show Kickstart da_Config FFh (a
reserved bus width), da_Size FFFFh and da_DiagPoint FFFFh: it could
copy 64 Kbytes of FFh and jump into them. So with `diag_valid` clear
the board says er_Type 81h and er_InitDiagVec 0, whatever HAS_FLASH
says; the host sets it once the image is in (smol68k's zp4: its
register bank's `$0007` bit 2), and a board built with a programmed
flash ties it high. **Picasso96 needs the flash**: `PicassoIV.card` opens
`PicassoIV.resource` at its FindCard entry and returns "no board"
without it (disassembled, offset 226h of the card file). Linux cirrusfb
needs nothing from it.

The firmware image (`PIV_FlashImage74`, 131072 bytes, from the vendor's
successor site; `/workspace/files/rtg-refs/picasso4/`, never in git)
settled one thing about this model: **its bytes 192-223 are the Zorro
III autoconfig block, and decoded as nybbles they are 91h, 18h, 30h,
0877h, serial 0, diag vector 0200h -- the values in the table above,
which had been generated from the IDs and WinUAE's reading before the
image was seen.** The Zorro II block is at bytes 0-31 (er_Type Cxh).
The firmware code that follows is what the ROM loader at +200h runs;
whether the flash view `flash[A >> 1]` serves it the way the real board
does is the first thing to watch with the image loaded.

## The windows (offsets from the board's base)

| Offset range       | What                                                                                                                                                      | Lanes                       | Source                             |
| ------------------ | --------------------------------------------------------------------------------------------------------------------------------------------------------- | --------------------------- | ---------------------------------- |
| +000000h           | the bank byte: bit 1 = registers instead of flash, bit 2 = the MMIO window, bit 7 = flash bank                                                            | byte                        | WinUAE                             |
| +000000h-3FFFFFh   | bank[1] = 0: the flash, byte at A is flash[A >> 1] (+10000h with bank[7]); writes program it                                                              | each lane its own byte      | WinUAE                             |
| +000404h           | bank[1] = 1: flicker-fixer control; reads 7Ch (revision 7, AGA type); the byte written is exported (mon_flifi, mon_rtg: the monitor switch, with CR51[3]) | byte                        | WinUAE                             |
| +000406h           | its I2C: bit 0 clock out, 1 data out, 2 clock in, 7 data in, looped back                                                                                  | byte                        | WinUAE                             |
| +000408h           | bit 7: interrupt pending (the chip's INTR#)                                                                                                               | byte                        | WinUAE                             |
| +200000h-207FFFh   | bank[2] = 1: the chip's B8000h-BFFFFh (memory-mapped BitBLT registers, the BC000h aperture)                                                               | byte preserving             | WinUAE                             |
| +400800h-40083Fh   | the bridge's own PCI configuration dwords (stored, decode nothing)                                                                                        | dword: byte A is byte A ^ 3 | WinUAE                             |
| +401000h-40103Fh   | the chip's PCI configuration space                                                                                                                        | dword: byte A is byte A ^ 3 | WinUAE                             |
| +600000h-6003FFh   | the chip's I/O space, 3B0h-3DFh                                                                                                                           | byte preserving             | cirrusfb                           |
| +800000h-FFFFFFh   | the frame buffer again: apertures 0 and 1                                                                                                                 | the chip's apertures        | WinUAE                             |
| +1000000h-1FFFFFFh | the chip's 16-Mbyte BAR0: aperture 0 at +0 (no swap), 1 at +400000h (within words), 2 at +800000h (within dwords), 3 at +C00000h                          | the chip's apertures        | cirrusfb (+0), the TRM's apertures |

**Byte preserving** means the byte the 68000 puts at address A is the
byte the chip sees at PCI address A: `D31-D24` is PCI lane 0. So a long
written at +1000000h lands in memory in address order, and a 16-bit
pixel written through +1400000h lands little-endian, which is what the
chip's aperture 1 is for (TRM 9.2.7.3). The two configuration windows
are the exception: the 68000 reads a configuration dword as a natural
long (`00B81013h` at +401000h), so there byte A is PCI byte A ^ 3.

The 64-Mbyte board (cirrusfb's quirk: the frame buffer at +2000000h) is
not modelled.

## The slot

`z_req` held until `z_ack`, `z_cfg` for the configuration space,
`z_slave` says the board answered (a read nobody answers is all ones:
the model acknowledges every request so a bus model can see the
difference). `int2_pull` is the chip's INTR#, open collector on /INT2;
no interrupt enable of the board's own was found (unverified). The real
Zorro III cycle (/FCS, /DS3-0, the multiplexed address and data, /DTACK,
/MTACK) is Super Buster's and is not modelled on the card; a pad layer
for the 100-pin slot is not written.

## Ports for a host that draws the picture (smol68k)

`pclk_stall` (1: no pixel clock this clock), `scan_hold` (no display
fetch) and the `mir_*` register mirror are the chip's (retrochips
`doc/gd5446.md`, "The memory port") passed through. All three idle at 0:
the board as it was. smol68k's A4000T build uses them: its display
memory is host DRAM, the host scans it out, and the pixel clock is
paced to the programmed rate (`docs/picasso4.md` in smol68k).

## Measured

`tb_picasso4`: 61 checks -- the configuration space nybble by nybble,
configure, shut up and the chain, every window with a long, a word and a
byte, the lane rules both ways, the flash with its bank bit, the
flicker-fixer bytes, a solid fill through the I/O window, a 64 x 16
8-bpp frame pixel for pixel (`obj_picasso4/picasso4-frame.ppm`), the
vertical interrupt on /INT2 and at +408h. `tb/mutants-picasso4.sh`: 24
defects, each caught. The bridge (`rtlbridge/amigachips_picasso4.h`):
34 checks, 190-310 ns a tick on this VM, the RTL frame and retrochips'
C render of the same registers agreeing pixel for pixel through the
board.

## AmigaOS 3.1 and Picasso96 2.0 on it (qemu-amiga, 22 Dec)

**Picasso96 opens the Workbench on this board**: Kickstart 3.1 on the
A4000 runs the flash's diag ROM, `PicassoIV.card` finds
`PicassoIV.resource`, `CirrusGD5446.chip` programs 640 x 480 x 8 and the
Workbench (`FakeNativeModes=Yes`) draws through the BitBLT engine --
title bar, icons, window, gadgets, all where the native screen has
them. Three faults stood in the way, one in the emulator's backplane and
two in the chip:

* qemu-amiga's Zorro III bus built every board's configuration space
  from its er_* bytes and answered er_InitDiagVec with 0, so the diag
  ROM never ran and `PicassoIV.resource` never existed ("Could not
  create graphics board context"). The bus now asks a board that can
  answer for itself; this one's ExpansionRom is the RTL's.
* CR11's interrupt bits (retrochips 14a8ab1): the core had Table 9-44's
  reading, the register page has the other; under the table's, P96's
  CR11 = 03h left the vertical interrupt asserted and AmigaOS spun in
  its INT2 chain reading +408h.
* The CRTC index (retrochips 529b986): six bits, so P96's writes to
  CR50-CR5E (video capture off) landed on CR10-CR1E and cleared
  CR17[7]; the CRTC stopped and the screen stayed dark.

And one in the host: the chip only aged while the guest touched it or a
display refreshed it, so P96 waiting in SetDisplay for a vertical
interrupt waited for ever under `-display none`. The device now clocks
the chip on a virtual-time timer.

**Open**: in the RTL's own frame the last eight pixels of each line are
black where the C render shows them, because P96 programs blank start
equal to display end, which the TRM forbids (retrochips
`doc/gd5446.md`, Unverified). The QEMU console shows the render.

## On the AS02MC04, for later

Nothing here has been near the card; these are the measurements the
decision will rest on, and the arithmetic from them.

**Where the frame buffer can live.** The KU3P has 12.7 Mb of block RAM
and 13.5 Mb of UltraRAM, 3.3 Mbytes in all (fpgaslop
`docs/as02mc04.md`), and two smol68k cores with their caches are already
67% of the part. The card's 4 Mbytes do not fit, and 2 Mbytes would
take every UltraRAM. So the frame buffer goes where main memory already
is: epyc's DRAM, through `slop_hostmem` -> `memarb` -> `slop_reqcdc` ->
`slop_memport` -> the xdma slave bridge (`docs/memport.md`,
`docs/architecture.md` 2.1). The chip's memory port is already that
shape -- a qword request/acknowledge the board answers -- and the top
module keeps it a port for exactly this reason.

**What an access costs on that path** (fpgaslop's figures, measured):
a read miss is a PCIe round trip, about 0.9 us through epyc's IOMMU;
`slop_hostmem` caches 256-byte lines and serves a hit in about five
cycles; posted writes are acknowledged in a couple of cycles and drain
at 18.7 Mbytes/s through `slop_memport`, 35 Mbytes/s with 256-byte lines
and posted writebacks; the AXI side is 2 Gbytes/s and the bound is
one line per round trip, 128-285 Mbytes/s.

**What the BitBLT engine does to memory** (this design, counted): a
qword of destination is one read and one write; a copy adds a source
read per qword (two where the alignment straddles); colour expansion
adds a source read per 64 pixels. `test_gd5446` measured a 512 x 256
8-bpp fill at 213,585 ticks for 16,384 qwords read and 16,384 written.

| Path for the frame buffer         | a 640 x 480 x 8 fill (38,400 qwords)                                 | a 640 x 480 scanout at 60 Hz |
| --------------------------------- | -------------------------------------------------------------------- | ---------------------------- |
| host DRAM, no cache               | 38,400 round trips x 0.9 us for the reads = 35 ms, plus the writes   | 18 Mbytes/s of reads: 20,000 round trips a frame uncached, 18 ms of every 16.7 |
| host DRAM through `slop_hostmem`  | 1 miss per 32 qwords: 1,200 x 0.9 us = 1.1 ms; writes posted, 307 Kbytes at 35 Mbytes/s = 8.8 ms | 1,200 line fetches a frame, 1.1 ms; about 18 Mbytes/s of the 128-285 available |
| on-card RAM (if there were enough) | 76,800 cycles at the core clock, under 1 ms                         | free                         |

So through the cache a fill is bound by posted-write bandwidth (about
9 ms a screen, 110 screens a second) and a scanout costs an eighth of
the bus -- both affordable, and the uncached path is not. The read
cache must be in front of the chip, and the display fetch's
line-sequential pattern is the one it is best at. **These are sums of
measured numbers, not a measurement**: the first thing to do on the
card is a fill and a frame with `slop_perf` watching.

**How the display reaches VNC.** The A4000 build's `a4k_scanout.sv`
writes every captured frame, line by line, into host memory for the
host tool to serve (about 11 Mbytes/s for 10 frames a second). The
RTG card needs less than that: if the frame buffer is in host DRAM
already, the host tool can render the picture itself from the chip's
register state and the bytes in its own RAM -- `retrochips_gd5446_render_state()`
is exactly that function, and it agrees with the RTL's pixels (the
bridge tests compare them). That needs the chip's CRTC, SR7, HDR,
palette and cursor registers readable from the host: a small mirror
in the design's HM page, or the same window the CPU uses. The
alternative, running the RTL scanout on the card and writing its
pixels out as `a4k_scanout` does, costs the 60-Hz scanout bandwidth
above plus the writeback, and buys only the proof that the pipeline's
pixels match -- which the emulator already gives.

**Measured size (24 Dec, out-of-context synthesis).** Vivado 2026.1,
`picasso4` (HAS_FLASH=1, `gd5446` with VRAM_MB=4 behind the `m_*` port,
retrochips 75f2dc8) for the xcku3p, 13 ns clock, synth only, no
placement. The frame buffer and flash are outside (the ports), so the
block RAM count is the board alone:

| Resource                     | Used  | KU3P total | Share  |
| ---------------------------- | ----- | ---------- | ------ |
| CLB LUTs                     | 8,196 | 162,720    | 5.04 % |
| LUT as memory (in the above) | 40    | 99,840     | 0.04 % |
| CLB FFs                      | 8,706 | 325,440    | 2.68 % |
| Block RAM                    | 0     | 360        | 0 %    |
| URAM                         | 0     | 48         | 0 %    |
| DSP                          | 0     | 1,368      | 0 %    |

Next to the A4000T + Zorro build (124.4k of 162.7k LUTs, 310.5 of 360
BRAM, no URAM free) it adds 8.2k LUTs and 8.7k FFs: 132.6k LUTs, 81.5 %,
so it fits on LUTs, and it needs no BRAM or DSP. The 4-Mbyte frame
buffer is what does not fit on chip (112 RAMB36 would be needed against
49.5 free), which is the host-DRAM path above. Timing at 13 ns is met
in synthesis with 9.4 ns of slack on the worst path (an estimate with no
routing). Place-and-route in the A4000 build is untested.

## Gaps

* The flicker fixer: the Amiga's video in and the scan doubler. The
  monitor switch is exported but does nothing on its own: `mon_flifi`
  is the byte last written to +404h, `mon_rtg` is 1 when +404h bit 0
  or the chip's CR51[3] (video capture, which Picasso96 sets to pass
  the Amiga through and cirrusfb clears) is clear -- WinUAE's rule,
  unverified on a board. smol68k's host reads it to choose between
  the Amiga's picture and the card's (docs/picasso4.md there).
* The flash's command sequences (a write is a plain byte write).
* Zorro II mode (products 15h-17h), the 64-Mbyte board.
* The Paloma (video-in), Pablo (video-out) and Concierto (sound)
  modules on the card's expansion connectors.
* Whatever the bridge's own PCI configuration registers do.

## Unverified

Every window marked WinUAE above; the flash's byte-per-word mapping and
its bank bit; the flicker-fixer bytes' values; the configuration
windows' dword lane rule; /INT2 following INTR# with no enable; the
diag vector 0200h. Closed by a Picasso IV on a bus analyser, not by RTL.
