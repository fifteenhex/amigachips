# Working on amigachips

Read `README.md` first for what the project is, and
`doc/roadmap.md` for what is done and what is next. This file is the
procedure.

## Rules

* **Commit as `Daniel's intern <intern@thingy.jp>`.** Configure it once
  per clone or pass `-c user.name=... -c user.email=...`.
* **No `Co-Authored-By` and no tool-attribution trailer of any kind.**
* **Commit messages state facts.** What changed, what is non-obvious,
  what was measured. Do not cite a file, symbol or commit that is not in
  this repository.
* **Push finished work to `origin/main`.** `origin` is
  `/workspace/git/amigachips.git`, a local bare repo — not the internet.
  It is the only way work leaves the sandbox, so "committed" is not
  "delivered". Publishing anywhere else is Daniel's job.
* **Every number in a doc or commit message is measured, not estimated.**
  `make area` for cell counts, the testbench output for check counts.

## The loop

```
make lint           Verilator -Wall; must be clean
make check          every testbench
make mutants        after changing a chip OR its testbench
```

`make check` passing is not sufficient on its own. If you changed RTL,
run `make mutants` — it is what says the testbench can still fail. If
you added behaviour, add a mutation for it; a chip whose mutation list
does not cover its new feature is a chip with an untested feature.

If a mutation reports `NOT COVERED`, the testbench has a hole. Fix the
testbench, do not delete the mutation.

## Adding a chip

Four files, in this order, and do not skip to the third:

1. `doc/<chip>.md` — the register map and pinout **first**, with the
   source for each fact named. If you cannot cite where a pin number or
   a register bit came from, mark it unverified in the doc rather than
   quietly encoding a guess in RTL.
2. `rtl/<chip>/<chip>.sv` — the functional core. Synchronous, one clock,
   pins as `out`/`oe` pairs, never a tristate. State advances on an
   enable (`phi2_en` and the like) so the core runs at any FPGA clock.
3. `tb/tb_<chip>.cpp` and `tb/mutants-<chip>.sh`.
4. `rtl/<chip>/<chip>_bus.sv` and `<chip>_pins.sv` — the real bus
   protocol, then the pad layer. Keep the pad layer free of logic:
   Verilator cannot simulate a pullup fighting an open-collector driver,
   so anything testable must live below it.

Then wire it into the `Makefile` — the block, and the wrapper in `PINS`,
which must be defined **before** `LINT_TOPS` because `:=` expands
immediately — and the status table in `doc/roadmap.md`.

## The pad layer

`doc/pads.md` is the reference; the two rules that bite:

* **Every shared line is a pull, not a value.** `assign x_n = pull ?
  1'b0 : 1'bz;` in one line, so a pin driven the wrong way is visible by
  reading rather than by simulating. If a core hands the wrapper a
  *value* for a wired-OR line, fix the core.
* **If a pad layer needs a decision, the decision belongs in the core.**
  A data bus cannot be driven from the read value — a register that
  reads zero and an address that is not ours are the same word — so
  Agnus, Denise and Paula have a `dout_oe` built from the same `sel_`
  wires that produce the values. Do not re-decode the address map in the
  wrapper: two decodes drift the moment one changes.

A wrapper is linted as a top module, and an unused-signal warning in one
is a **disconnected pin** rather than noise. That is the only cover a
tristate gets, so do not waive it.

## Conventions that have a reason

* **`ac_edge` for every asynchronous input.** It synchronises *and*
  samples at the rate the real chip sampled, so a bouncing line cannot
  be counted more than once per bus period. Do not hand-roll a two-flop
  synchroniser and an edge detect; the first version of `ac_edge` left
  reset holding 0 while the pins it watches idle high, which fabricated
  an edge on release and put every keyboard byte one bit out of step.
* **Interrupt sources are combinational pulses that land ON the
  enable tick.** The interrupt register only samples on that tick, so a
  registered pulse is one clock late and arrives never. This has already
  cost one debugging session.
* **Pulse outputs are held for a whole bus period**, not one FPGA clock.
  A 100 MHz core emitting a 10 ns pulse where the chip emitted 1.4 us is
  a pin nothing downstream will see.
* **Lint waivers go in `rtl/amigachips.vlt` with the reason.** A waiver
  for an actual bug does not belong there; fix the RTL.

## References

Not in this repo; fetched into `/workspace/files/amigachips-refs/` on
this VM (ask Daniel before fetching anything else):

* `minimig-mist/rtl/minimig/` — the chipset in Verilog, modularised per
  chip. The behavioural reference, and the thing to cross-check against.
  It has no testbenches, and `doc/cia8520.md` lists where it diverges
  from the die.
* `minimig-de1/rtl/minimig/` — an older, less split-up version of the
  same.
* `zorro/zorro3.pdf` + `z3_add.pdf` — the **Zorro III Bus
  Specification** rev 1.10 and its 1993 addendum. Primary. The slot
  pinout, the drive groups and every cycle; quoted in `doc/zorro.md`.
* `zorro/Commodore_A4000-A3000_Hardware_Developer_Notes_v1.11_ocr.pdf` —
  the same Zorro III chapters plus the **local bus slot**, the **video
  slot** and chapter 15, **Genlock Interface Guidelines**, which is
  where ERSY's rules come from. OCR'd, so read quotations carefully.
* `pinouts/hard_j.html` — the **Hardware Reference Manual's Appendix
  J**, "Custom Chip Pin Allocation List": Agnus, Fat Agnus, Denise and
  Paula, pin by pin. Incomplete in three places, which the wrappers
  name.
* `schematics/` — the **Amiga 3000 Rev 9, A4000 Rev B, A2000 Rev 6,
  A1200 Rev 2 and CD32 Rev 4** schematics, all as vector PDFs with a
  text layer (the scanned editions are no use). Thirteen chips' pin
  tables came off them with `tools/sym_pins.py`; `tools/README.md` says
  which sheet each is on and what is left.
* `datasheets/mos_6500-1.pdf` — the **6500/1 One-Chip Microcomputer**
  datasheet, which is the keyboard MCU's package (the 6570-036 is the
  same die with different mask-programmed firmware).

**Reading a pinout: extract it, do not type it.** `tools/` has the two
scripts, and the rule that goes with them is in its README — report what
is missing, and reproduce a damaged document rather than repairing it by
inference. A pin table typed by hand cannot be checked, and a wrong pin
number is the one mistake in this project that destroys hardware.

Primary sources that settled specific questions are cited in the RTL and
in each chip's doc. The two that come up most are Ronald van Dijk's
pinout tables (via `amiga-stuff.com`) and the 6502.org forum's 8520 die
dissection.
