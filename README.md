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

**Four chips done: the 8520 CIA, the 5719 Gary, the 8364 Paula and
the 8362 Denise.**
Verified in simulation only; nothing here has been on an FPGA or in an
Amiga yet.

```
$ make check
lint: clean
...
amigachips: all checks passed     <- 16 testbenches

$ make mutants
mutants-cia8520:          all 16 mutations were caught
mutants-cia8520_bus:      all  8 mutations were caught
mutants-gary5719:         all 22 mutations were caught
mutants-paula_int:        all 20 mutations were caught
mutants-paula_audio:      all 19 mutations were caught
mutants-paula_pots:       all 11 mutations were caught
mutants-paula_uart:       all 18 mutations were caught
mutants-paula_floppy:     all 24 mutations were caught
mutants-paula8364:        all 14 mutations were caught
mutants-denise_bitplanes: all  8 mutations were caught
mutants-denise_sprites:   all  9 mutations were caught
mutants-denise_priority:  all  8 mutations were caught
mutants-denise_collision: all  9 mutations were caught
mutants-denise_colortable:all  8 mutations were caught
mutants-denise_mouse:     all  7 mutations were caught
mutants-denise8362:       all  7 mutations were caught
```

**590 checks across 16 testbenches, 208 of 208 mutations caught.**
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
