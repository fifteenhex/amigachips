# The pad layer

Every chip in this project has **two** deliverables, and this file is
about the second one. The first is the core: a synchronous block with
`out`/`oe` pin pairs instead of tristates, which is the form that can be
simulated, mutated and reasoned about. The second is the pad layer: the
`<chip>_pins.sv` wrapper that turns those pairs into the pins a real
part has.

The split exists because the two halves fail in completely different
ways, and mixing them hides both. A core with the wrong register
behaviour fails in simulation, every time, on a testbench. A pad layer
with the wrong *drive type* passes every simulation ever written and
then destroys a 35-year-old motherboard.

## What a pad layer asserts

Three things, and each is a claim about the real chip:

1. **Which pins are bidirectional**, and when the part drives them. A
   data bus is driven during a read of this chip's own registers and at
   no other time; drive it a cycle too long and it fights the next
   master on the bus.

2. **The drive type of every shared line.** There are three kinds in
   this machine:

   | | What it means | Written as |
   |---|---|---|
   | **push-pull** | this chip is the only driver | `assign x = v;` |
   | **open drain** | a wired-OR line: pull low or let go, **never** drive high | `assign x = pull ? 1'b0 : 1'bz;` |
   | **tri-state** | driven both ways while enabled, released otherwise | `assign x = oe ? v : 1'bz;` |

   An open-drain line driven high is the single most destructive
   mistake available here. `/DTACK`, `/RESET`, `/HALT`, `/INT2`,
   `/DSACK`, `/BR`, `/BERR`, the CD32's keyboard pair and I²C's two
   wires are all shared with other devices that are pulling them low at
   the same time, and a push-pull driver on one of them is a short
   circuit through two output stages — not a logic error, a current
   path.

   **And every one of them is read back AS A PIN, not as the drive.**
   That is the same claim from the other side and it is where this
   project has found the most bugs: an I²C master that read its own SDA
   drive would never see a device acknowledge; a keyboard end that read
   its own KDAT would see a handshake it generated itself; Akiko's
   `IF_DATA` is driven by the drive half the time and by Akiko the
   other half, which is the entire reason `IF_DIR` is a pin. Each of
   those cores takes the pin as a separate input from the value it
   drives, and each has a mutation that connects them together.

3. **The bus protocol at the pins**: which strobe qualifies an access,
   whether the chip answers byte-wide or word-wide, and what it does
   while somebody else owns the bus.

## What a pad layer does NOT assert

**Pin numbers**, except where a document gives them. Eight chips here
have one:

| | From |
|---|---|
| CIA 8520 | the 6526/8520 datasheets |
| Gary 5719 | the Commodore *A500/A2000 Gary Specification* |
| Agnus, Denise, Super Denise, Paula | the *Amiga Hardware Reference Manual*, Appendix J |
| Fat Agnus, the ECS Agnus, Ramsey, Amber, the DMAC, Super Buster, Fat Gary | the Amiga 3000 Rev 9 schematic, read off the symbols with `tools/sym_pins.py` |
| Alice, Lisa | the Amiga 4000 Rev B schematic, likewise |
| Buster | the Amiga 2000 Rev 6 schematic |
| Gayle | the Amiga 1200 Rev 2 schematic, merged from three fragments |
| Budgie | the Amiga 1200 Rev 2 schematic, merged from four fragments |
| Akiko | the CD32 Rev 4 schematic, merged from four fragments |
| Bridgette | the Amiga 4000 Rev B schematic, merged from two |
| the keyboard MCU | the *6500/1 One-Chip Microcomputer* datasheet |

Fat Agnus is in **both**, and the two disagree in three places — which
is the strongest argument for keeping a document's own words: a single
source would have been believed.

Those wrappers carry the table pin by pin in their header, with the
mapping to the wrapper's own ports. **Where the document is itself
incomplete the wrapper says so rather than filling the gap in**: the
appendix gives Denise four mouse pins where quadrature needs eight, and
gives Fat Agnus's pin 18 three different signals while omitting six
others. Reproducing a damaged table honestly is more useful than
repairing it by inference, because the repair would be indistinguishable
from the document in a year's time.

Budgie's, Akiko's and Bridgette's tables were **partial** for a long
time — their symbols are spread across four, four and two sheets — and
each stated its count rather than rounding up, because a partial table
that says so is useful and a completed one would be a fabrication. All
three are complete now, found with `tools/sym_find.py`, which asks the
document which pages a designator appears on. The habit of stating the
count is what made it obvious they were worth going back for.

The keyboard MCU is a case of its own: the *package* is known from the
6500/1 datasheet and the *assignment* is not, because which port bits
carry KCLK and KDAT lives in the mask ROM and in the keyboard's own
wiring. That is the opposite way round from every other chip here. A
package and a pin count can be read off a photograph of a board; which
signal is on pin 23 cannot, and a replacement built on a guessed pinout
is a part that shorts a supply into an output the first time it is
powered. So those wrappers carry the electrical layer and the signal
names, say in their header that the numbering is absent, and leave the
mapping to a constraints file written by whoever has the document.

**The expansion bus is a different case.** The Zorro II and III *slot*
is fully specified — all 100 pins in all four bus modes, with the drive
type of every one — so [Buster](buster.md) and
[Super Buster](superbuster.md) have the bus they talk to as well as
(for Super Buster) their own package. See [zorro.md](zorro.md).

That is why the roadmap has **two** columns rather than one: `pads` for
the electrical layer, which is here for every chip, and `pinout` for the
numbering, which is here for all of them, in one form or another.

## How it is verified, and why that is weaker

**Lint, and that is all.** A tristate is the one thing Verilator cannot
model honestly in a C++ testbench: `1'bz` becomes a value rather than an
absence, so a testbench "proving" that two drivers coexist proves
nothing at all. Writing one would be worse than not writing one,
because it would look like cover.

What lint does buy is real, and the Makefile lints every wrapper as a
top module for exactly this reason: an unused-signal warning in a
wrapper is a **disconnected pin**. The wrapper's only job is to connect
things, so a signal it does not use is a pin that goes nowhere, and that
is the characteristic pad-layer bug — the one that makes a replacement
chip work for everything except the one feature whose pin was dropped.

The rest of the cover is the shape of the code. Every open-drain pin in
this project is written as

```systemverilog
assign x_n = x_pull ? 1'b0 : 1'bz;
```

in one line, next to every other one, so that a pin driven the wrong way
is visible by reading rather than by simulating. A core that produced a
*value* for a shared line instead of a *pull* would make that impossible
to write, which is why the cores are built the way they are.

## Before putting any of this in a real machine

**These are 5 V parts.** Every chip here is from a machine whose bus
runs at 5 V, and every FPGA that can be bought now is 3.3 V or lower on
its I/O. A pad layer is not a level translator: it says what to drive
and when, not at what voltage. A replacement needs level shifters with
the right direction control on every bidirectional line, and the
direction control for a wired-OR line is not the same as for a
tri-state one.

**And the timing is in clocks, not nanoseconds.** The cores here are
synchronous to a clock that the real chips do not have in the same
form; where a real part answers a strobe with a propagation delay, these
answer it on a clock edge. For an FPGA Amiga that is the right thing.
For a drop-in replacement it is a constraint to be checked against the
bus timing of the machine, per chip, with a scope.

Each chip's own doc has a "what needs a document" or "open questions"
section naming what is still missing for it specifically.
