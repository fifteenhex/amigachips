# zvirtio: virtio-mmio as a Zorro III card

`rtl/zvirtio/zvirtio.sv`, with the AutoConfig block the Zorro cards
share, `rtl/zorro/zorro_autoconfig.sv`. Testbench `tb/tb_zvirtio.cpp`,
mutations `tb/mutants-zvirtio.sh`.

**This board does not exist.** It is the Amiga's way of offering the
virtio-mmio transports smol68k's host backends already serve: a Zorro
III AutoConfig board, found by expansion.library or by a bootloader
acting for it, so that Linux learns of the transports from its ConfigDev
list instead of from `virtio_mmio.device=` on a 256-byte command line.
What is taken from a document is the AutoConfig (the Zorro III Bus
Specification, chapter 8) and virtio-mmio itself (the virtio 1.x
specification's MMIO transport, version 2, as QEMU implements it). The
rest -- the IDs, the map, the interrupt -- is invented, and said so.

## AutoConfig

| register        | value | meaning                                                                                                                         |
| --------------- | ----- | ------------------------------------------------------------------------------------------------------------------------------- |
| er_Type         | $81   | Zorro III, 64 Kbytes, no ROM, not linked into memory, not chained                                                               |
| er_Product      | $56   | 'V', **invented**                                                                                                               |
| er_Flags        | $10   | an I/O board, can be shut up, unextended size; bit 4 (reserved, must be 1 for Zorro III)                                        |
| er_Manufacturer | $07DB | "Hacker Test Board" in Linux's `zorro_ids.h`: the number used for boards nobody assigned one to. **Not assigned to this board** |
| er_SerialNumber | 0     |                                                                                                                                 |
| er_InitDiagVec  | 0     | no ROM                                                                                                                          |

The configuration space is at `$FF00_0000`: each register's high nybble
in the top four bits of the byte at `$FF00_0000 + R`, its low nybble at
`+ R + $100`, every register but er_Type complemented. A byte at `$48`
latches A23-A16 and a byte at `$44` (A31-A24) configures, or a word at
`$44` carries A31-A16 and configures; anything written to `$4C` shuts
the board up. Either asserts /CFGOUT. Only while /CFGIN is asserted
does the board answer at all.

`zorro_autoconfig.sv` also does Zorro II (`ZORRO3 = 0`): the
configuration space at `$E8_0000`, the low nybble at `R + 2`, and a byte
written to `$48` configures. The A2065 uses that half.

## The board

| offset          | what                                                                    |
| --------------- | ----------------------------------------------------------------------- |
| `$0000 + $200n` | virtio-mmio transport n, n = 0..7; the first `N_DEV` (default 4) fitted |
| `$1000`         | ID, `'ZVIO'` = `$5A56494F`, big-endian, read only                       |
| `$1004`         | the number of transports fitted, read only                              |
| `$1008`         | bit 0: the transports' interrupt, live, read only                       |
| the rest        | reads 0; writes are ignored                                             |

**Byte order.** A virtio-mmio register is little-endian. The board
carries it byte for byte: the byte at board offset A is the transport's
byte A, on the lane the Zorro III bus gives address A (D31-D24 for the
lowest in the longword). A 68k long read therefore sees a register
byte-reversed, and Linux's `readl()`, which on m68k is `in_le32()`,
swaps it back. That is QEMU's `DEVICE_LITTLE_ENDIAN` on a big-endian
CPU, and macchips' NuBus virtio card has the same rule.

A transport that is not fitted reads 0 everywhere, so its MagicValue is
0 and virtio-mmio's probe declines it.

**The interrupt** is the transports' one line, on /INT2 (or /INT6 with
`INT6 = 1`), only while the board is configured and not shut up. Linux
gets it as `IRQ_AMIGA_PORTS`, which is shared: virtio-mmio requests it
shared and reads its own InterruptStatus.

## The transports are not in this module

The board offers them on its `t_*` port: one access at a time, the
longword's offset in the 4 Kbytes, the lanes exactly as the bus had
them, held until `t_ack`. In the testbench the transports are a byte
array. In smol68k's Amiga builds they are the four `slop_virtio` slots
smol68k's control hub already has, which the host backend (`smol68kctl
virtio`) serves; there, an access to the first 4 Kbytes of the
configured board is steered to the hub before it reaches the bus, which
is why the port exists rather than a transport inside the card (see
smol68k's `docs/zorro.md`).

## Gaps

* **No bus master.** The virtqueues are in the Amiga's memory, and on a
  real Zorro III backplane a card would have to fetch them itself
  (/BRn, /BGn, a master cycle). In smol68k the device side is the host,
  which reaches guest memory directly. macchips' NuBus card has the same
  gap.
* No pads and no pinout: a card is a core on the slot port, as the
  Picasso IV is.
