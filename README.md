# amigachips

Recreations of the Amiga custom chips in SystemVerilog, each one usable
two ways: as a block in an FPGA design, and as a **pin-compatible
replacement for the real part** in a real Amiga.

The second half is the point. There are good open Amiga cores already —
minimig and its descendants boot a whole machine on an FPGA, and they
are where a lot of the behaviour in here was cross-checked from. But a
whole-machine core and a replacement chip are different problems. A core
can talk to its CIA with a chip-select and a write strobe; a replacement
has to answer a 6800-style synchronous cycle on the 68000's E clock. A
core can drive every pin push/pull; a replacement that does will fight
the Amiga's pullups and the other CIA's wired-OR interrupt line. A core
is signed off when the machine boots; a replacement has to behave as the
die behaves, including the parts no software has exercised yet.

So each chip here is built as two layers — a tested synchronous core,
and a thin pad wrapper carrying the real pinout and the real per-pin
drive types — and each one gets a testbench that can fail.

## Current state

**Three chips done: the 8520 CIA, the 5719 Gary and the 8364 Paula.**
Verified in simulation only; nothing here has been on an FPGA or in an
Amiga yet.

```
$ make check
lint: clean
...
passed: 0 failure(s)     <- tb_cia8520,     106 checks
passed: 0 failure(s)     <- tb_cia8520_bus,  19 checks
passed: 0 failure(s)     <- tb_gary5719,     64 checks
passed: 0 failure(s)     <- tb_paula_int,    46 checks
passed: 0 failure(s)     <- tb_paula_audio,  43 checks
passed: 0 failure(s)     <- tb_paula_pots,   35 checks
passed: 0 failure(s)     <- tb_paula_uart,   29 checks
passed: 0 failure(s)     <- tb_paula_floppy, 51 checks
passed: 0 failure(s)     <- tb_paula8364,    29 checks
amigachips: all checks passed

$ make mutants
mutants-cia8520:     all 16 mutations were caught
mutants-cia8520_bus: all  8 mutations were caught
mutants-gary5719:    all 22 mutations were caught
mutants-paula_int:   all 20 mutations were caught
mutants-paula_audio: all 19 mutations were caught
mutants-paula_pots:  all 11 mutations were caught
mutants-paula_uart:  all 18 mutations were caught
mutants-paula_floppy:all 24 mutations were caught
mutants-paula8364:   all 14 mutations were caught
```

**429 checks across 9 testbenches, 152 of 152 mutations caught.**

| Chip | What it does | Area | Doc |
|---|---|---|---|
| **8520 CIA** (×2 per machine) | keyboard, mouse buttons, parallel port, serial handshake, floppy control latch, timers, /INT2 and /INT6 | 1034 cells, 289 flops | [doc](doc/cia8520.md) |
| **5719 Gary** | address decode, /DTACK generation, the ROM overlay that lets a machine boot, video-bus buffers | 66 cells, 10 flops | [doc](doc/gary5719.md) |
| **8364 Paula** | all five blocks and the chip level: interrupts (the whole machine's), four audio channels, the floppy, the UART, the pots | 4429 cells, 739 flops | [doc](doc/paula8364.md) |

Both are real chips to start with rather than toys. The CIAs fail often
— they sit on the external connectors and take the static — and Gary
decides whether the machine comes up at all. Both are self-contained
enough to verify properly, which Agnus and Denise are not.

Paula is unchanged from OCS through AGA, so that one chip covers every
Amiga ever made. Two of its features are deliberately **not**
implemented — audio modulation and write precompensation — and both are
recorded in its doc rather than left to be discovered.

Writing these found several bugs in this code, a list of gaps in the
reference implementation, and the fact that the official Commodore Gary
specification is unfinished and self-contradictory in places. All of it
is in the per-chip docs, including what is still **unverified** —
Gary's /DTACK phase against C1 and C3 is a guess, and it is the one
thing to check before trusting that chip in a working machine.

[`doc/roadmap.md`](doc/roadmap.md) is the list of every chip in the
family and where each one stands.

## Building

Needs **verilator** and, for `make area`, **yosys**. No vendor
toolchain, no Vivado, nothing downloaded.

```
make check      every testbench — this is the one to run
make lint       Verilator -Wall over every chip and pin wrapper
make mutants    put known bugs back and require a failure (~1 min)
make area       yosys cell counts
```

## Why mutation testing

`make check` printing a screen of `ok` means nothing on its own. A
testbench that has never been seen to fail is not evidence — in a
sibling project two separate rewrites of one testbench turned out to be
placebos that passed identically with the bug reintroduced, and both
printed a screen of `ok`.

So `tb/mutants-*.sh` puts each known bug back into the RTL and requires
the testbench to fail. The 16 mutations for the 8520 are: the two bugs
this code actually shipped with for an hour, four behaviours minimig's
CIA has that the real die does not, two places where the 8520 differs
from the 6526, and eight single-bit slips in decode, masking and
handshaking. A mutation that still passes is reported as
`NOT COVERED` rather than quietly ignored, and finding one is how the
port-read test got fixed.

## Layout

```
rtl/common/        helpers shared by every chip
rtl/<chip>/        <chip>.sv        the functional core
                   <chip>_bus.sv    the real bus protocol
                   <chip>_pins.sv   pad layer: pinout and drive types
tb/                self-checking testbenches and mutation scripts
doc/<chip>.md      pinout, registers, what is verified, what is not
doc/roadmap.md     every chip in the family
```

## Provenance and licence

**GPL-2.0-only.** This is written with minimig, Minimig-AGA and WinUAE
open alongside as behavioural references, so it is not a clean-room
implementation and GPLv2 — the licence minimig and the wider Amiga FPGA
world use — is the honest choice.

Where a behaviour came from a specific source, the RTL says so at the
point it matters. The two that come up most:

* **Ronald van Dijk's pinout tables** (via `amiga-stuff.com`) for pin
  numbering and what each pin connects to in each machine.
* **the 6502.org forum's 8520 die dissection** for the differences
  between the 8520 and the 6526 — the 24-bit event counter, the
  one-cycle interrupt delay, and the pad drive types, none of which are
  in the datasheet.

## Warning

Nothing here has been in a real Amiga. Before it is, note that every one
of these sockets is **5 V TTL** and every FPGA that can run these cores
is 3.3 V or lower: wiring one directly to an Amiga's bus will eventually
destroy the FPGA, the Amiga, or both. Several pins are open-collector or
open-drain on the original die and must stay that way through any level
translation. Each chip's doc has the per-pin table.
