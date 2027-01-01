# amigachips - recreations of the Amiga custom chips.
#
#   make check      every testbench (this is the one to run)
#   make lint       Verilator -Wall over every chip and pin wrapper
#   make mutants    put known bugs back and require a failure
#   make area       yosys cell counts per block
#   make clean
#
# Nothing here needs a vendor toolchain. Everything runs with verilator
# and yosys, both of which are packaged.
#
# ADDING A BLOCK: add its name to BLOCKS, then set SRC_<name> and
# (if the top module is not <name>) TOP_<name>. A testbench at
# tb/tb_<name>.cpp and a mutation script at tb/mutants-<name>.sh are
# picked up automatically. There are about twenty chips still to go, so
# the per-block rules are generic rather than copied.
#
# SPDX-License-Identifier: GPL-2.0-only

VERILATOR ?= verilator
YOSYS     ?= yosys

VFLAGS := --cc --exe --build -j 0 -O2 --x-assign fast --x-initial fast
VINC   := -Irtl/common -Irtl/cia8520 -Irtl/gary5719 -Irtl/paula8364 \
          -Irtl/denise8362 -Irtl/agnus8367 -Irtl/kbd6570 -Irtl/gayle -Irtl/akiko -Irtl/ramsey \
           -Irtl/dmac -Irtl/fatgary -Irtl/amber -Irtl/buster -Irtl/superbuster -Irtl/bridgette -Irtl/budgie \
           -Irtl/zorro -Irtl/zvirtio -Irtl/a2065 -Iretrochips/rtl/am7990 \
           -Irtl/a4091 -Iretrochips/rtl/ncr53c710 -Iretrochips/rtl/common -Iretrochips/rtl/scsi \
           -Irtl/picasso4 -Iretrochips/rtl/gd5446
VLT    := rtl/amigachips.vlt

COMMON := rtl/common/ac_edge.sv

# ---- the blocks --------------------------------------------------------
#
# Pin wrappers are NOT simulated: their tristates are the one thing
# Verilator cannot model honestly. They are covered by lint (LINT_TOPS
# below) and by synthesis.

BLOCKS := cia8520 cia8520_nolatch cia8520_bus gary5719 \
          paula_int paula_audio paula_audio_fast paula_pots paula_uart paula_floppy \
          paula_dmal \
          paula8364 paula_precomp \
          denise_bitplanes denise_sprites denise_priority \
          denise_collision denise_colortable denise_mouse denise8362 \
          denise_super denise_lisa denise_burst denise_opts \
          agnus_beam agnus_copper agnus_copper_ecs agnus_blitter agnus_dma \
          agnus_bpldma agnus_bpldma_aga agnus_ptrdma agnus_ptrdma_fast agnus_sprdma \
          agnus8367 agnus_fat agnus_ecs agnus_alice agnus_alice_wide \
          kbd6570 gayle gayle_a600 gayle_pcmcia akiko akiko_mem akiko_io akiko_decode akiko_cd akiko_i2s ramsey dmac dmac_a3000 fatgary amber buster superbuster bridgette bridgette_8242 budgie budgie_clocks budgie_xbus \
          zvirtio a2065 a2065_dyn a4091 picasso4

# THE PICASSO IV is a Zorro III card around a catalogue chip, the Cirrus
# Logic CL-GD5446, which lives in retrochips (the submodule at
# retrochips/, GPL-2.0-or-later; see retrochips/doc/consumers.md). The
# chip's files are compiled from there in place; nothing is copied.
GD5446_RTL := retrochips/rtl/gd5446/gd5446_blt.sv \
              retrochips/rtl/gd5446/gd5446_scan.sv \
              retrochips/rtl/gd5446/gd5446.sv
SRC_picasso4    := $(GD5446_RTL) rtl/picasso4/picasso4.sv
GFLAGS_picasso4 := -GHAS_FLASH=1

CIA_CORE := rtl/cia8520/cia8520.sv \
            rtl/cia8520/cia8520_timer.sv \
            rtl/cia8520/cia8520_tod.sv \
            rtl/cia8520/cia8520_sp.sv \
            rtl/cia8520/cia8520_int.sv

SRC_cia8520     := $(COMMON) $(CIA_CORE)
SRC_cia8520_bus := $(COMMON) $(CIA_CORE) rtl/cia8520/cia8520_bus.sv
# The core again with no TOD read latch (TOD_LATCH=0, a real A4000's CIA-B).
SRC_cia8520_nolatch := $(SRC_cia8520)
TOP_cia8520_nolatch := cia8520
GFLAGS_cia8520_nolatch := -GTOD_LATCH=0
SRC_gary5719    := rtl/gary5719/gary5719.sv
SRC_paula_int   := rtl/paula8364/paula_int.sv
SRC_paula_audio := rtl/paula8364/paula_audio.sv \
                   rtl/paula8364/paula_audio_channel.sv
# Paula's audio again, with a fast CPU's DMA wait (DMAOFF_RESTART).
SRC_paula_audio_fast := $(SRC_paula_audio)
TOP_paula_audio_fast := paula_audio
GFLAGS_paula_audio_fast := -GDMAOFF_RESTART=1
SRC_paula_pots  := rtl/paula8364/paula_pots.sv
SRC_paula_uart  := rtl/paula8364/paula_uart.sv
SRC_paula_precomp := rtl/paula8364/paula_precomp.sv
SRC_paula_floppy := rtl/paula8364/paula_floppy.sv

SRC_kbd6570       := rtl/kbd6570/kbd6570.sv
SRC_gayle_pcmcia  := rtl/gayle/gayle_pcmcia.sv
SRC_gayle         := rtl/gayle/gayle_pcmcia.sv rtl/gayle/gayle.sv
SRC_akiko         := rtl/akiko/akiko.sv
SRC_akiko_mem     := rtl/akiko/akiko_mem.sv
SRC_akiko_io      := rtl/akiko/akiko_io.sv
SRC_akiko_decode  := rtl/akiko/akiko_decode.sv
SRC_akiko_cd      := $(COMMON) rtl/akiko/akiko_cd.sv
SRC_akiko_i2s     := rtl/akiko/akiko_i2s.sv
SRC_ramsey        := rtl/ramsey/ramsey.sv
SRC_fatgary       := rtl/fatgary/fatgary.sv
SRC_amber         := rtl/amber/amber.sv
SRC_buster        := rtl/buster/buster.sv
SRC_superbuster   := rtl/superbuster/superbuster.sv $(SRC_buster)
SRC_bridgette     := rtl/bridgette/bridgette.sv
SRC_bridgette_8242 := rtl/bridgette/bridgette_8242.sv
SRC_budgie        := rtl/budgie/budgie.sv
SRC_budgie_clocks := rtl/budgie/budgie_clocks.sv
SRC_budgie_xbus   := rtl/budgie/budgie_xbus.sv
SRC_dmac          := rtl/dmac/dmac.sv
SRC_dmac_a3000    := rtl/dmac/dmac_a3000.sv $(SRC_dmac)

# THE ZORRO CARDS (rtl/zorro: the AutoConfig block they share).
ZORRO_AC          := rtl/zorro/zorro_autoconfig.sv
SRC_zvirtio       := $(ZORRO_AC) rtl/zvirtio/zvirtio.sv
# the A2065 around retrochips' Am7990 core (the submodule at retrochips/,
# compiled in place, nothing copied: see retrochips/doc/consumers.md)
AM7990_RTL        := retrochips/rtl/am7990/am7990_tx.sv retrochips/rtl/am7990/am7990_rx.sv \
                     retrochips/rtl/am7990/am7990.sv
SRC_a2065         := $(ZORRO_AC) $(AM7990_RTL) rtl/a2065/a2065_sia.sv rtl/a2065/a2065.sv
GFLAGS_a2065      := -GSERIAL=1193046
# The card again with the serial number (the Ethernet address) a port the host writes, as
# smol68k's zcage builds it (SERIAL_DYN); SERIAL is then the reset value nothing uses.
SRC_a2065_dyn     := $(SRC_a2065)
TOP_a2065_dyn     := a2065
GFLAGS_a2065_dyn  := -GSERIAL=1193046 -GSERIAL_DYN=1
# the A4091 around retrochips' 53C710, with a cable and retrochips' SCSI
# target on it (a4091_cable is the testbench's top); the 250 ms selection
# timer shortened as retrochips' own testbench shortens it
NCR710_RTL        := retrochips/rtl/common/rc_sync.sv retrochips/rtl/ncr53c710/ncr53c710.sv
SRC_a4091         := $(ZORRO_AC) $(NCR710_RTL) retrochips/rtl/scsi/scsi_target.sv \
                     rtl/a4091/a4091.sv rtl/a4091/a4091_cable.sv
TOP_a4091         := a4091_cable
GFLAGS_a4091      := -GSTO_TICKS=4000

SRC_agnus_beam    := rtl/agnus8367/agnus_beam.sv
SRC_agnus_copper  := rtl/agnus8367/agnus_copper.sv
# The copper again, as ECS and AGA build it: CDANG opens every register.
SRC_agnus_copper_ecs := $(SRC_agnus_copper)
TOP_agnus_copper_ecs := agnus_copper
GFLAGS_agnus_copper_ecs := -GECS=1
SRC_agnus_blitter := rtl/agnus8367/agnus_blitter.sv
SRC_agnus_dma     := rtl/agnus8367/agnus_dma.sv
SRC_agnus_bpldma  := rtl/agnus8367/agnus_bpldma.sv
# The bitplane engine again, as Alice builds it (eight planes): the AGA
# hard-limit behaviour measured on a real A4000.
SRC_agnus_bpldma_aga := $(SRC_agnus_bpldma)
TOP_agnus_bpldma_aga := agnus_bpldma
GFLAGS_agnus_bpldma_aga := -GECS=1 -GPLANES=8
SRC_agnus_ptrdma  := rtl/agnus8367/agnus_ptrdma.sv
SRC_agnus_ptrdma_fast := $(SRC_agnus_ptrdma)
TOP_agnus_ptrdma_fast := agnus_ptrdma
GFLAGS_agnus_ptrdma_fast := -GAUD_LC_AT_ON=1
SRC_agnus_sprdma  := rtl/agnus8367/agnus_sprdma.sv

SRC_agnus8367 := rtl/agnus8367/agnus8367.sv \
                 rtl/agnus8367/agnus_beam.sv \
                 rtl/agnus8367/agnus_copper.sv \
                 rtl/agnus8367/agnus_blitter.sv \
                 rtl/agnus8367/agnus_dma.sv \
                 rtl/agnus8367/agnus_bpldma.sv \
                 rtl/agnus8367/agnus_ptrdma.sv \
                 rtl/agnus8367/agnus_sprdma.sv

# Fat Agnus wraps the whole of Agnus, so it needs all of it. Defined
# AFTER SRC_agnus8367 because := expands immediately -- referencing it
# earlier silently gave an empty list, and the build only worked because
# the -I path happened to find the modules by name.
SRC_agnus_fat := rtl/agnus8367/agnus_fat.sv $(SRC_agnus8367)
SRC_agnus_ecs := rtl/agnus8367/agnus_ecs.sv $(SRC_agnus_fat)
SRC_agnus_alice := rtl/agnus8367/agnus_alice.sv $(SRC_agnus_fat)
# Alice again, built with WIDE_MEM: a 64-bit memory block per access.
# A block that is a PARAMETERISATION of another names its top (TOP_) and
# the parameters (GFLAGS_), and lint, check and area all use both.
SRC_agnus_alice_wide := $(SRC_agnus_alice)
TOP_agnus_alice_wide := agnus_alice
GFLAGS_agnus_alice_wide := -GWIDE_MEM=1

SRC_denise_bitplanes  := rtl/denise8362/denise_bitplanes.sv
SRC_denise_sprites    := rtl/denise8362/denise_sprites.sv
SRC_denise_priority   := rtl/denise8362/denise_priority.sv
SRC_denise_collision  := rtl/denise8362/denise_collision.sv
SRC_denise_colortable := rtl/denise8362/denise_colortable.sv
SRC_denise_mouse      := rtl/denise8362/denise_mouse.sv

SRC_denise8362 := rtl/denise8362/denise8362.sv \
                  rtl/denise8362/denise_burst.sv \
                  rtl/denise8362/denise_bitplanes.sv \
                  rtl/denise8362/denise_sprites.sv \
                  rtl/denise8362/denise_priority.sv \
                  rtl/denise8362/denise_collision.sv \
                  rtl/denise8362/denise_colortable.sv \
                  rtl/denise8362/denise_mouse.sv

# AFTER SRC_denise8362: these are := assignments, so a reference to a
# variable defined later expands to nothing and the build silently
# finds the modules by -I path instead of by the list.
SRC_denise_super := rtl/denise8362/denise_super.sv $(SRC_denise8362)
SRC_denise_burst := rtl/denise8362/denise_burst.sv
SRC_denise_opts  := rtl/denise8362/denise_opts.sv
SRC_denise_lisa  := rtl/denise8362/denise_lisa.sv \
                    rtl/denise8362/denise_opts.sv $(SRC_denise8362)

SRC_paula_dmal  := rtl/paula8364/paula_dmal.sv

# The whole chip: the six blocks wired together.
SRC_paula8364   := rtl/paula8364/paula8364.sv \
                   rtl/paula8364/paula_int.sv \
                   rtl/paula8364/paula_audio.sv \
                   rtl/paula8364/paula_audio_channel.sv \
                   rtl/paula8364/paula_floppy.sv \
                   rtl/paula8364/paula_uart.sv \
                   rtl/paula8364/paula_pots.sv \
                   rtl/paula8364/paula_dmal.sv

# ---- the pad layers ----------------------------------------------------
#
# One per chip, each `$(SRC_<chip>)` plus its wrapper. The CIA's and
# Gary's carry a real pin table; the rest carry the electrical layer
# only, the numbering being absent. See doc/pads.md.
PINS := cia8520_pins gary5719_pins ramsey_pins fatgary_pins \
        buster_pins gayle_pins kbd6570_pins akiko_pins \
        dmac_pins superbuster_pins bridgette_pins bridgette_8242_pins budgie_pins \
        amber_pins paula8364_pins denise8362_pins \
        denise_super_pins denise_lisa_pins agnus8367_pins \
        agnus_fat_pins agnus_ecs_pins agnus_alice_pins

SRC_cia8520_pins  := $(SRC_cia8520_bus) rtl/cia8520/cia8520_pins.sv
SRC_gary5719_pins := $(SRC_gary5719) rtl/gary5719/gary5719_pins.sv
SRC_ramsey_pins   := $(SRC_ramsey) rtl/ramsey/ramsey_pins.sv
SRC_fatgary_pins  := $(SRC_fatgary) rtl/fatgary/fatgary_pins.sv
SRC_buster_pins   := $(SRC_buster) rtl/buster/buster_pins.sv
SRC_gayle_a600    := rtl/gayle/gayle_a600.sv $(SRC_gayle)

SRC_gayle_pins    := $(SRC_gayle) rtl/gayle/gayle_pins.sv
SRC_kbd6570_pins  := $(SRC_kbd6570) rtl/kbd6570/kbd6570_pins.sv
SRC_akiko_pins    := $(SRC_akiko) $(SRC_akiko_mem) $(SRC_akiko_io) \
                     rtl/akiko/akiko_pins.sv
SRC_dmac_pins     := $(SRC_dmac) rtl/dmac/dmac_pins.sv
SRC_bridgette_pins := $(SRC_bridgette) rtl/bridgette/bridgette_pins.sv
SRC_bridgette_8242_pins := $(SRC_bridgette_8242) rtl/bridgette/bridgette_8242_pins.sv
SRC_budgie_pins   := $(SRC_budgie) $(SRC_budgie_clocks) \
                     $(SRC_budgie_xbus) rtl/budgie/budgie_pins.sv
SRC_amber_pins    := $(SRC_amber) rtl/amber/amber_pins.sv
SRC_paula8364_pins := $(SRC_paula8364) rtl/paula8364/paula8364_pins.sv
SRC_denise8362_pins := $(SRC_denise8362) \
                       rtl/denise8362/denise8362_pins.sv
SRC_denise_super_pins := $(SRC_denise_super) \
                         rtl/denise8362/denise_super_pins.sv
SRC_denise_lisa_pins := $(SRC_denise_lisa) \
                        rtl/denise8362/denise_lisa_pins.sv
SRC_agnus8367_pins := $(SRC_agnus8367) rtl/agnus8367/agnus8367_pins.sv
SRC_agnus_fat_pins := $(SRC_agnus_fat) rtl/agnus8367/agnus_fat_pins.sv
SRC_agnus_ecs_pins := $(SRC_agnus_ecs) rtl/agnus8367/agnus_ecs_pins.sv
SRC_agnus_alice_pins := $(SRC_agnus_alice) \
                        rtl/agnus8367/agnus_alice_pins.sv
SRC_superbuster_pins := $(SRC_superbuster) \
                        rtl/superbuster/superbuster_pins.sv

# BEFORE LINT_TOPS, and := is why: a reference to a variable defined
# later expands to nothing, which is how a previous version of this
# file linted no wrappers at all while printing "lint: clean".

# Tops that are linted. Every pin wrapper is here: the wrapper is the
# only place some signals are used, so an unused-signal warning there is
# a real disconnection rather than noise.
# Every block, plus the pin wrappers, which have no testbench of their
# own: a tristate is the one thing Verilator cannot model honestly, so
# lint is all the cover they get -- and an unused-signal warning in a
# wrapper is a real disconnection rather than noise.
LINT_TOPS := $(BLOCKS) $(PINS)

TOP_cia8520_bus := cia8520_bus

# ---- targets -----------------------------------------------------------

CHECKS  := $(addprefix check-,$(BLOCKS))

# Mutation targets are derived from the scripts that EXIST, not from
# BLOCKS: a block without a mutation script would otherwise make
# `make mutants` die on a missing file halfway through, which is how
# this was found. Target names here use the script's own hyphens.
MUT_NAMES := $(patsubst tb/mutants-%.sh,%,$(wildcard tb/mutants-*.sh))
MUTANTS   := $(addprefix mutants-,$(MUT_NAMES))

# STATIC pattern rules below, not plain pattern rules. GNU make does
# NOT apply implicit or pattern rules to targets named in .PHONY, so
# `check-%:` plus a .PHONY listing meant every testbench was silently
# skipped -- `make check` printed "all checks passed" having run only
# the linter. A static pattern rule is an explicit rule and works.
.PHONY: all check lint mutants area clean $(CHECKS) $(MUTANTS)

all: check

check: lint $(CHECKS)
	@echo "amigachips: all checks passed"

lint:
	@$(foreach t,$(LINT_TOPS), \
		$(VERILATOR) --lint-only -Wall $(VINC) \
			--top-module $(if $(TOP_$(t)),$(TOP_$(t)),$(t)) $(GFLAGS_$(t)) \
			$(VLT) $(SRC_$(t)) &&) true
	@echo "lint: clean"

# One build-and-run rule for every block.
$(CHECKS): check-%:
	@rm -rf obj_$*
	@$(VERILATOR) $(VFLAGS) $(VINC) -Mdir obj_$* \
		--top-module $(if $(TOP_$*),$(TOP_$*),$*) $(GFLAGS_$*) \
		$(VLT) $(SRC_$*) tb/tb_$*.cpp > /dev/null
	@./obj_$*/V$(if $(TOP_$*),$(TOP_$*),$*)

# ---- mutation testing --------------------------------------------------
#
# Not part of `make check`: it rebuilds a design once per mutation and
# takes a minute or so per block. Run it after changing a block OR its
# testbench -- it is what tells you the testbench can still fail.
mutants: $(MUTANTS)

$(MUTANTS): mutants-%:
	@./tb/mutants-$*.sh

# ---- area --------------------------------------------------------------
#
# Generic synthesis, so these are cell counts rather than LUTs for a
# particular part. Useful for "did that change cost anything", not for
# "will it fit".
# Flattened before counting: without it yosys prints a per-submodule
# breakdown as well as the total, and a naive grep adds the two together
# -- which reported the 8520 as having 810 flip-flops instead of 289.
area:
	@$(foreach b,$(BLOCKS), \
		printf '%-16s' "$(b)" && \
		$(YOSYS) -p "read_verilog -sv $(SRC_$(b)); \
			synth -top $(if $(TOP_$(b)),$(TOP_$(b)),$(b)); \
			flatten; opt_clean; stat" 2>&1 | \
		awk '/^=== /{c=0; f=0} /^ +[0-9]+ cells/{c=$$1} \
		     /\$$_[SD]*DFF/{f+=$$1} \
		     END{printf "%6d cells %5d flops\n", c, f}' &&) true

clean:
	rm -rf obj_* *.log
