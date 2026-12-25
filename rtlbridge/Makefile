# rtlbridge - the chips, as a library an emulator can link.
#
#   make                 build build/libamigachips.a
#   make check           build and run the bridge's own smoke tests
#   make clean
#
# WHY THIS EXISTS. Everything else in this repo is checked by testbenches
# this project wrote, which is the weakest kind of evidence there is: a
# testbench and a core written by the same hand agree about the same
# misunderstanding. This library lets an EMULATOR drive the RTL instead
# -- qemu-amiga's devices call these headers and the chips that answer
# are the ones in rtl/ -- so the testbench becomes Kickstart, and the
# bar becomes "does the machine boot".
#
# ONE LIBRARY, NOT ONE PER CHIP, and that is not tidiness: each
# verilated model needs the verilator runtime, and two static libraries
# that each carry a copy of it collide at the host's link. One archive,
# one runtime, one -lamigachips.
#
# The output is a plain static library plus a C header per chip, so the
# host needs neither verilator nor C++ knowledge, only -lstdc++.
#
# ADDING A CHIP: add its name to MODELS_L and SHIMS_L, set SRC_<chip>
# and TOP_<chip>, write <chip>_shim.cpp and amigachips_<chip>.h, and
# (please) a test_<chip>.c that checks the LIBRARY rather than the
# chip. A shim over more than one model lists them in MOD_<shim>.
#
# SPDX-License-Identifier: GPL-2.0-only

VERILATOR ?= verilator
RTL       := ..
BUILD     := build

# THE LIBRARY IS THE DEFAULT GOAL and it is said here rather than left
# to the first rule in the file: the pad layer's generated wrapper is a
# rule with a real target, and it sits beside the chip it belongs to --
# which quietly made IT the default and `make` a no-op.
.DEFAULT_GOAL := all

VERILATOR_ROOT ?= $(shell $(VERILATOR) --getenv VERILATOR_ROOT)
VINC           := $(VERILATOR_ROOT)/include

VFLAGS := --cc -O2 --x-assign fast --x-initial fast -Wall -Wno-fatal \
          -I$(RTL)/rtl/common -I$(RTL)/rtl/cia8520 -I$(RTL)/rtl/kbd6570 \
          -I$(RTL)/rtl/akiko -I$(RTL)/rtl/paula8364 \
          -I$(RTL)/rtl/gayle -I$(RTL)/rtl/fatgary -I$(RTL)/rtl/ramsey \
          -I$(RTL)/rtl/dmac -I$(RTL)/rtl/agnus8367 \
          -I$(RTL)/rtl/gary5719 -I$(RTL)/rtl/budgie -I$(RTL)/rtl/amber \
          $(RTL)/rtl/amigachips.vlt

CXXFLAGS ?= -O2 -g -fPIC -std=c++17
CFLAGS   ?= -O2 -g -Wall

# THE VERILATED MODELS, one per top-level module...
MODELS_L := cia ciapins kbd kbdpins akiko akikoio akikocd akikodec akikopins \
            akikomem akikoi2s paulaint paulapots paulafloppy paulauart \
            blitter blitterocs copper copperocs \
            bpldma bpldmaocs bpldmaecs dmaslots sprdma ptrdma \
            alice agnusecs agnusfat denisesuper deniselisa paulachip \
            paulapins denisepins dsuperpins dlisapins \
            alicepins agnusecspins agnusfatpins agnusocspins \
            alice23 agnusecs2m alice23pins agnusecs2mpins \
            beam beamecs desprites depri despritesocs depriocs \
            debpl debplaga demouse declx declxocs \
            colortable colortableocs denise amber amberpins gayle gaylepins \
            gary garypins \
            budgie budgiexbus budgieclk budgiepins \
            fatgary ramsey fatgarypins ramseypins \
            buster superbuster busterpins sbusterpins \
            bridgette bridgefn bridgettepins bridgefnpins \
            dmac2091 dmacpins gayle600 \
            dmac paulaaudio \
            picasso4 picasso4flash

# ...and the SHIMS, which are usually one per model and are not always:
# Fat Gary and Ramsey share the $00DE0000 register page and a host
# cannot ask either of them a question without asking the other, so
# they have one shim between them. MOD_<shim> names the models a shim
# needs headers for; it defaults to the shim's own name.
SHIMS_L := cia kbd akiko paulaint paulapots paulafloppy paulauart \
           blitter copper agnusdma agnus paula beam desprites debpl \
           deniseio \
           colortable \
           denise \
           amber \
           gayle gary \
           budgie \
           mobo \
           buster bridgette \
           dmac dmac2091 \
           paulaaudio \
           picasso4
MOD_picasso4 := picasso4 picasso4flash
MOD_mobo := fatgary ramsey fatgarypins ramseypins
MOD_agnusdma := bpldma bpldmaocs bpldmaecs dmaslots sprdma ptrdma
MOD_copper := copper copperocs
MOD_blitter := blitter blitterocs
MOD_beam := beam beamecs
MOD_agnus := alice agnusecs agnusfat \
             alicepins agnusecspins agnusfatpins agnusocspins \
             alice23 agnusecs2m alice23pins agnusecs2mpins
MOD_denise := denise denisesuper deniselisa \
              denisepins dsuperpins dlisapins
MOD_paula := paulachip paulapins
MOD_buster := buster superbuster busterpins sbusterpins
MOD_gayle := gayle gayle600 gaylepins
MOD_bridgette := bridgette bridgefn bridgettepins bridgefnpins
MOD_dmac2091 := dmac2091 dmacpins
MOD_desprites := desprites depri despritesocs depriocs
MOD_debpl := debpl debplaga
MOD_deniseio := demouse declx declxocs
MOD_colortable := colortable colortableocs
MOD_cia := cia ciapins
MOD_kbd := kbd kbdpins
MOD_gary := gary garypins
MOD_amber := amber amberpins
MOD_akiko := akiko akikoio akikocd akikodec akikomem akikoi2s \
              akikopins
MOD_budgie := budgie budgiexbus budgieclk budgiepins

TOP_cia := cia8520
SRC_cia := $(RTL)/rtl/common/ac_edge.sv \
           $(RTL)/rtl/cia8520/cia8520.sv \
           $(RTL)/rtl/cia8520/cia8520_timer.sv \
           $(RTL)/rtl/cia8520/cia8520_tod.sv \
           $(RTL)/rtl/cia8520/cia8520_sp.sv \
           $(RTL)/rtl/cia8520/cia8520_int.sv

# THE SAME CHIP THROUGH ITS PADS, which is a different model and a
# different question: cia8520_pins.sv is the 8520 as a DIP-40 -- real
# pin names, real bidirectional pads, open collector where the die has
# it -- with cia8520_bus.sv under it turning the 68000's E clock and
# /CS into the core's enables. Nothing else in this library reaches
# either module, and until this was built no pad layer in the repo was
# in anything.
#
# A host cannot drive a verilated inout directly (the chip's released
# 'z resolves to zero and overwrites it), so the model is the pad
# layer with a generated host-side driver around it: mkpinwrap.py,
# which also makes every pin a pulled-up net so a released pin reads
# high as a board's would.
TOP_ciapins := cia8520_pins_wrap
SRC_ciapins := $(BUILD)/pinwrap/cia8520_pins_wrap.sv \
               $(RTL)/rtl/cia8520/cia8520_pins.sv \
               $(RTL)/rtl/cia8520/cia8520_bus.sv \
               $(SRC_cia)

$(BUILD)/pinwrap/cia8520_pins_wrap.sv: $(RTL)/rtl/cia8520/cia8520_pins.sv \
                                       mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< cia8520_pins $@

TOP_kbd := kbd6570
SRC_kbd := $(RTL)/rtl/kbd6570/kbd6570.sv

# ...and the keyboard MCU through ITS pads, which is the second pad
# layer in this library: one inout (KDAT, open drain both ways) and
# two open-drain outputs, which is the whole connector.
TOP_kbdpins := kbd6570_pins_wrap
SRC_kbdpins := $(BUILD)/pinwrap/kbd6570_pins_wrap.sv \
               $(RTL)/rtl/kbd6570/kbd6570_pins.sv \
               $(RTL)/rtl/kbd6570/kbd6570.sv

$(BUILD)/pinwrap/kbd6570_pins_wrap.sv: $(RTL)/rtl/kbd6570/kbd6570_pins.sv \
                                       mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< kbd6570_pins $@

TOP_akiko := akiko
SRC_akiko := $(RTL)/rtl/akiko/akiko.sv

# ...AND THE REST OF THE CONSOLE, which akiko.sv is not: five more top
# levels in rtl/akiko, each a separate job with separate pins, and
# none of them reachable from C until now. akiko.sv does not
# instantiate any of them -- they are siblings, not submodules -- so a
# survey that assumed otherwise counted them as built when nothing
# compiled them at all. See amigachips_akiko.h.
# ...and the whole part in its socket, which is all six blocks on one
# package -- and where the chip DECODES /RAMEN rather than being told.
TOP_akikopins := akiko_pins_wrap
SRC_akikopins := $(BUILD)/pinwrap/akiko_pins_wrap.sv \
                 $(RTL)/rtl/akiko/akiko_pins.sv \
                 $(RTL)/rtl/akiko/akiko.sv \
                 $(RTL)/rtl/akiko/akiko_io.sv \
                 $(RTL)/rtl/akiko/akiko_cd.sv \
                 $(RTL)/rtl/akiko/akiko_decode.sv \
                 $(RTL)/rtl/akiko/akiko_mem.sv \
                 $(RTL)/rtl/akiko/akiko_i2s.sv \
                 $(RTL)/rtl/common/ac_edge.sv

$(BUILD)/pinwrap/akiko_pins_wrap.sv: $(RTL)/rtl/akiko/akiko_pins.sv \
                                     mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< akiko_pins $@

TOP_akikoio := akiko_io
SRC_akikoio := $(RTL)/rtl/akiko/akiko_io.sv

TOP_akikocd := akiko_cd
SRC_akikocd := $(RTL)/rtl/akiko/akiko_cd.sv \
               $(RTL)/rtl/common/ac_edge.sv

TOP_akikodec := akiko_decode
SRC_akikodec := $(RTL)/rtl/akiko/akiko_decode.sv

TOP_akikomem := akiko_mem
SRC_akikomem := $(RTL)/rtl/akiko/akiko_mem.sv

TOP_akikoi2s := akiko_i2s
SRC_akikoi2s := $(RTL)/rtl/akiko/akiko_i2s.sv

# THE WHOLE OF PAULA, as one chip: the interrupts and the IPL pins,
# the four audio channels, the disk, the UART and the paddles, with
# DMAL between her and Agnus. See amigachips_paula.h for what the
# interface costs against the five block bridges beside it.
TOP_paulachip := paula8364
SRC_paulachip := $(RTL)/rtl/paula8364/paula8364.sv \
                 $(RTL)/rtl/paula8364/paula_int.sv \
                 $(RTL)/rtl/paula8364/paula_pots.sv \
                 $(RTL)/rtl/paula8364/paula_floppy.sv \
                 $(RTL)/rtl/paula8364/paula_uart.sv \
                 $(RTL)/rtl/paula8364/paula_audio.sv \
                 $(RTL)/rtl/paula8364/paula_audio_channel.sv \
                 $(RTL)/rtl/paula8364/paula_dmal.sv \
                 $(RTL)/rtl/paula8364/paula_precomp.sv

TOP_paulapins := paula8364_pins_wrap
SRC_paulapins := $(BUILD)/pinwrap/paula8364_pins_wrap.sv \
                 $(RTL)/rtl/paula8364/paula8364_pins.sv \
                 $(SRC_paulachip)

$(BUILD)/pinwrap/paula8364_pins_wrap.sv: \
		$(RTL)/rtl/paula8364/paula8364_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< paula8364_pins $@

TOP_paulaint := paula_int
SRC_paulaint := $(RTL)/rtl/paula8364/paula_int.sv

TOP_paulapots := paula_pots
SRC_paulapots := $(RTL)/rtl/paula8364/paula_pots.sv

# THE BIT CELL IS TWO COLOUR CLOCKS HERE, not the seven that 2 us works
# out to.
# The divisor is a parameter of the core because the real figure is in
# no document this project has found; the bridge borrows the bit ENGINE
# -- the sync search, the framing, the counting, the DSKLEN interlock --
# and the host supplies the timing from its own clock, as it did before.
# See rtlbridge/amigachips_paulafloppy.h.
TOP_paulafloppy := paula_floppy
SRC_paulafloppy := $(RTL)/rtl/paula8364/paula_floppy.sv
CCK_PER_BIT_FAST := 2
CCK_PER_BIT_SLOW := 4
GEN_paulafloppy := -GCCK_PER_BIT_FAST=$(CCK_PER_BIT_FAST) \
                   -GCCK_PER_BIT_SLOW=$(CCK_PER_BIT_SLOW)

TOP_paulauart := paula_uart
SRC_paulauart := $(RTL)/rtl/paula8364/paula_uart.sv

TOP_budgie := budgie
SRC_budgie := $(RTL)/rtl/budgie/budgie.sv

# ...and the other two jobs in the package, which budgie.sv does not
# instantiate: they are siblings of the decode, not submodules of it.
TOP_budgiepins := budgie_pins_wrap
SRC_budgiepins := $(BUILD)/pinwrap/budgie_pins_wrap.sv \
                  $(RTL)/rtl/budgie/budgie_pins.sv \
                  $(RTL)/rtl/budgie/budgie.sv \
                  $(RTL)/rtl/budgie/budgie_xbus.sv \
                  $(RTL)/rtl/budgie/budgie_clocks.sv

$(BUILD)/pinwrap/budgie_pins_wrap.sv: $(RTL)/rtl/budgie/budgie_pins.sv \
                                      mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< budgie_pins $@

TOP_budgiexbus := budgie_xbus
SRC_budgiexbus := $(RTL)/rtl/budgie/budgie_xbus.sv

TOP_budgieclk := budgie_clocks
SRC_budgieclk := $(RTL)/rtl/budgie/budgie_clocks.sv

TOP_gary := gary5719
SRC_gary := $(RTL)/rtl/gary5719/gary5719.sv

# ...and the part in the socket, which is the same decode with its
# real pins: see mkpinwrap.py for why the wrapper is needed.
TOP_garypins := gary5719_pins_wrap
SRC_garypins := $(BUILD)/pinwrap/gary5719_pins_wrap.sv \
                $(RTL)/rtl/gary5719/gary5719_pins.sv \
                $(RTL)/rtl/gary5719/gary5719.sv

$(BUILD)/pinwrap/gary5719_pins_wrap.sv: \
		$(RTL)/rtl/gary5719/gary5719_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< gary5719_pins $@

# BUILT AS AGA, which is a superset: an OCS guest never writes
# BPLCON3, so bank and LOCT stay zero and the behaviour is the
# OCS one -- and a host that wants to read a colour back can.
TOP_amber := amber
SRC_amber := $(RTL)/rtl/amber/amber.sv

TOP_amberpins := amber_pins_wrap
SRC_amberpins := $(BUILD)/pinwrap/amber_pins_wrap.sv \
                 $(RTL)/rtl/amber/amber_pins.sv \
                 $(RTL)/rtl/amber/amber.sv

$(BUILD)/pinwrap/amber_pins_wrap.sv: $(RTL)/rtl/amber/amber_pins.sv \
                                     mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< amber_pins $@

TOP_denise := denise8362
SRC_denise := $(RTL)/rtl/denise8362/denise8362.sv \
              $(RTL)/rtl/denise8362/denise_bitplanes.sv \
              $(RTL)/rtl/denise8362/denise_sprites.sv \
              $(RTL)/rtl/denise8362/denise_priority.sv \
              $(RTL)/rtl/denise8362/denise_collision.sv \
              $(RTL)/rtl/denise8362/denise_colortable.sv \
              $(RTL)/rtl/denise8362/denise_mouse.sv \
              $(RTL)/rtl/denise8362/denise_burst.sv \
              $(RTL)/rtl/denise8362/denise_opts.sv

# ...and the two named parts that wrap it: a Super Denise, which is
# the ECS one, and a LISA, which is AGA's. Same pixel pipeline, and
# the wrappers are what set the parameters and bring out the pins
# each part really has -- Lisa's option straps, Super Denise's
# external blanking.
DENISE_SUB := $(RTL)/rtl/denise8362/denise8362.sv \
              $(RTL)/rtl/denise8362/denise_bitplanes.sv \
              $(RTL)/rtl/denise8362/denise_sprites.sv \
              $(RTL)/rtl/denise8362/denise_priority.sv \
              $(RTL)/rtl/denise8362/denise_collision.sv \
              $(RTL)/rtl/denise8362/denise_colortable.sv \
              $(RTL)/rtl/denise8362/denise_mouse.sv \
              $(RTL)/rtl/denise8362/denise_burst.sv \
              $(RTL)/rtl/denise8362/denise_opts.sv

TOP_denisesuper := denise_super
SRC_denisesuper := $(RTL)/rtl/denise8362/denise_super.sv $(DENISE_SUB)
PFX_denisesuper := Vdenise_super_chip

TOP_deniselisa := denise_lisa
SRC_deniselisa := $(RTL)/rtl/denise8362/denise_lisa.sv $(DENISE_SUB)
PFX_deniselisa := Vdenise_lisa_chip

# Denise's half of the sprites: the shifters and the priority
# resolver behind them. Built as the AGA part for the same reason the
# colour table is -- 64-bit shifters and BPLCON4's palette offsets are
# the superset, and a guest that never writes them gets the older
# behaviour anyway.
# ...and all three parts in their sockets.
TOP_denisepins := denise8362_pins_wrap
SRC_denisepins := $(BUILD)/pinwrap/denise8362_pins_wrap.sv \
                  $(RTL)/rtl/denise8362/denise8362_pins.sv $(DENISE_SUB)

$(BUILD)/pinwrap/denise8362_pins_wrap.sv: \
		$(RTL)/rtl/denise8362/denise8362_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< denise8362_pins $@

TOP_dsuperpins := denise_super_pins_wrap
SRC_dsuperpins := $(BUILD)/pinwrap/denise_super_pins_wrap.sv \
                  $(RTL)/rtl/denise8362/denise_super_pins.sv \
                  $(RTL)/rtl/denise8362/denise_super.sv $(DENISE_SUB)

$(BUILD)/pinwrap/denise_super_pins_wrap.sv: \
		$(RTL)/rtl/denise8362/denise_super_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< denise_super_pins $@

TOP_dlisapins := denise_lisa_pins_wrap
SRC_dlisapins := $(BUILD)/pinwrap/denise_lisa_pins_wrap.sv \
                 $(RTL)/rtl/denise8362/denise_lisa_pins.sv \
                 $(RTL)/rtl/denise8362/denise_lisa.sv $(DENISE_SUB)

$(BUILD)/pinwrap/denise_lisa_pins_wrap.sv: \
		$(RTL)/rtl/denise8362/denise_lisa_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< denise_lisa_pins $@

# HDELAY=1 IS THE CHIP'S, so it is the bridge's too: every Denise
# instantiates its sprites with it (denise8362.sv -- a real A4000 shows
# a sprite one lores pixel right of the window position with the same
# number). The block's default is 0 so that its own testbench keeps
# the positions it names, and building the block with the default here
# kept that fix out of the emulator: the Workbench pointer sat a lores
# pixel left of where Intuition put the mouse.
TOP_desprites := denise_sprites
SRC_desprites := $(RTL)/rtl/denise8362/denise_sprites.sv
GEN_desprites := -GWIDTH=64 -GHDELAY=1

TOP_depri := denise_priority
SRC_depri := $(RTL)/rtl/denise8362/denise_priority.sv
GEN_depri := -GPLANES=8

# ...and both of them as the OCS/ECS part: sixteen-bit sprite
# shifters, six planes, and no BPLAM or PF2OF to apply.
TOP_despritesocs := denise_sprites
SRC_despritesocs := $(RTL)/rtl/denise8362/denise_sprites.sv
GEN_despritesocs := -GWIDTH=16 -GHDELAY=1
PFX_despritesocs := Vdenise_sprites_ocs

TOP_depriocs := denise_priority
SRC_depriocs := $(RTL)/rtl/denise8362/denise_priority.sv
GEN_depriocs := -GPLANES=6
PFX_depriocs := Vdenise_priority_ocs

# Denise's bitplane shifters, where BPLCON1's scroll and the
# dual-playfield split live -- six planes on a Denise or Super Denise
# and eight on a Lisa, which is a different part and a different
# build.
# Denise's other two blocks: the mouse counters (a quadrature
# decoder, not a pair of registers) and the collision detector.
TOP_demouse := denise_mouse
SRC_demouse := $(RTL)/rtl/denise8362/denise_mouse.sv

TOP_declx := denise_collision
SRC_declx := $(RTL)/rtl/denise8362/denise_collision.sv
GEN_declx := -GPLANES=8

TOP_declxocs := denise_collision
SRC_declxocs := $(RTL)/rtl/denise8362/denise_collision.sv
GEN_declxocs := -GPLANES=6
PFX_declxocs := Vdenise_collision_ocs

TOP_debpl := denise_bitplanes
SRC_debpl := $(RTL)/rtl/denise8362/denise_bitplanes.sv
GEN_debpl := -GPLANES=6

TOP_debplaga := denise_bitplanes
SRC_debplaga := $(RTL)/rtl/denise8362/denise_bitplanes.sv
GEN_debplaga := -GPLANES=8
PFX_debplaga := Vdenise_bitplanes_aga

TOP_colortable := denise_colortable
SRC_colortable := $(RTL)/rtl/denise8362/denise_colortable.sv
GEN_colortable := -GAGA=1

# ...and the OCS part, which is a different chip: 32 registers of
# twelve bits, no LOCT, no bank and no 256-colour anything. An OCS
# guest cannot reach what is not there.
TOP_colortableocs := denise_colortable
SRC_colortableocs := $(RTL)/rtl/denise8362/denise_colortable.sv
GEN_colortableocs := -GAGA=0
PFX_colortableocs := Vdenise_colortable_ocs

# ...and the fetch engine is the AGA one for the same reason: PLANES=8
# is what turns FMODE on, and FMODE is how an AGA program fetches two
# or four words at a time. An OCS guest never writes it and gets the
# OCS fetch anyway, where a six-plane build would give an AGA guest a
# word count that is four times short -- which looks like a picture
# sheared across the screen.
#
# ECS=1 IS THE CHIP'S, as HDELAY is Denise's: agnus8367.sv passes its
# own ECS down to the fetch engine, and Alice is built with ECS=1
# (agnus_alice.sv). The block's default is 0, and building it with the
# default kept DIWHIGH -- the window's high bits as registers -- out of
# every machine.
GEN_bpldma := -GPLANES=8 -GECS=1

# ...and the six-plane part, which is every Agnus before Alice: six
# bitplane pointers, no FMODE and no page mode.
TOP_bpldmaocs := agnus_bpldma
SRC_bpldmaocs := $(RTL)/rtl/agnus8367/agnus_bpldma.sv
GEN_bpldmaocs := -GPLANES=6
PFX_bpldmaocs := Vagnus_bpldma_ocs

# ...and the ECS part between them: six pointers, no FMODE, and
# DIWHIGH. An A500 with an 8372A, an A600, an A3000.
TOP_bpldmaecs := agnus_bpldma
SRC_bpldmaecs := $(RTL)/rtl/agnus8367/agnus_bpldma.sv
GEN_bpldmaecs := -GPLANES=6 -GECS=1
PFX_bpldmaecs := Vagnus_bpldma_ecs

TOP_paulaaudio := paula_audio
SRC_paulaaudio := $(RTL)/rtl/paula8364/paula_audio.sv \
                  $(RTL)/rtl/paula8364/paula_audio_channel.sv

# THE FETCH RATE IS THE SLOT ALLOCATOR'S, not the fetch engine's, so
# the shim carries both models and wires them together the way the
# chip level does: agnus_bpldma asks and agnus_dma grants.
TOP_bpldma := agnus_bpldma
SRC_bpldma := $(RTL)/rtl/agnus8367/agnus_bpldma.sv

TOP_dmaslots := agnus_dma
SRC_dmaslots := $(RTL)/rtl/agnus8367/agnus_dma.sv

# ...and the sprite engine with the pointer block under it, which is
# where every sprite, audio and disk pointer in the machine lives.
# THE BEAM COUNTERS, twice: an OCS Agnus has no BEAMCON0 and no
# programmable beam, and an ECS one has both. Which a machine gets is
# the machine's business, so the bridge builds both and the host says
# which it has -- that is what an ECS or AGA "variant" amounts to for
# this block.
TOP_beam := agnus_beam
SRC_beam := $(RTL)/rtl/agnus8367/agnus_beam.sv
GEN_beam := -GECS=0

TOP_beamecs := agnus_beam
SRC_beamecs := $(RTL)/rtl/agnus8367/agnus_beam.sv
GEN_beamecs := -GECS=1
PFX_beamecs := Vagnus_beam_ecs

# THE WHOLE OF ALICE, as one chip: the beam, the copper, the blitter,
# the slot allocator, the fetch engines, the pointers and the DRAM
# controller, with the real pins between them. See
# amigachips_agnus.h for what that costs a host.
TOP_alice := agnus_alice
SRC_alice := $(RTL)/rtl/agnus8367/agnus_alice.sv \
             $(RTL)/rtl/agnus8367/agnus_fat.sv \
             $(RTL)/rtl/agnus8367/agnus8367.sv \
             $(RTL)/rtl/agnus8367/agnus_beam.sv \
             $(RTL)/rtl/agnus8367/agnus_copper.sv \
             $(RTL)/rtl/agnus8367/agnus_blitter.sv \
             $(RTL)/rtl/agnus8367/agnus_dma.sv \
             $(RTL)/rtl/agnus8367/agnus_bpldma.sv \
             $(RTL)/rtl/agnus8367/agnus_ptrdma.sv \
             $(RTL)/rtl/agnus8367/agnus_sprdma.sv

# ...and the same chip as the two parts before her: a Fat Agnus and
# a Fatter (ECS) one. Same pins, different silicon inside.
TOP_agnusfat := agnus_fat
SRC_agnusfat := $(RTL)/rtl/agnus8367/agnus_fat.sv \
             $(RTL)/rtl/agnus8367/agnus8367.sv \
             $(RTL)/rtl/agnus8367/agnus_beam.sv \
             $(RTL)/rtl/agnus8367/agnus_copper.sv \
             $(RTL)/rtl/agnus8367/agnus_blitter.sv \
             $(RTL)/rtl/agnus8367/agnus_dma.sv \
             $(RTL)/rtl/agnus8367/agnus_bpldma.sv \
             $(RTL)/rtl/agnus8367/agnus_ptrdma.sv \
             $(RTL)/rtl/agnus8367/agnus_sprdma.sv
PFX_agnusfat := Vagnus_fat_chip

TOP_agnusecs := agnus_ecs
SRC_agnusecs := $(RTL)/rtl/agnus8367/agnus_ecs.sv \
             $(RTL)/rtl/agnus8367/agnus_fat.sv \
             $(RTL)/rtl/agnus8367/agnus8367.sv \
             $(RTL)/rtl/agnus8367/agnus_beam.sv \
             $(RTL)/rtl/agnus8367/agnus_copper.sv \
             $(RTL)/rtl/agnus8367/agnus_blitter.sv \
             $(RTL)/rtl/agnus8367/agnus_dma.sv \
             $(RTL)/rtl/agnus8367/agnus_bpldma.sv \
             $(RTL)/rtl/agnus8367/agnus_ptrdma.sv \
             $(RTL)/rtl/agnus8367/agnus_sprdma.sv
PFX_agnusecs := Vagnus_ecs_chip

# THE IDENTIFICATION AND THE CHIP RAM ARE THE PART'S TOO: VPOSR bits
# 14..8 and how many address bits reach the DRAM are parameters of the
# cores, and a machine that has a 2 MB Fatter Agnus ($22, an A500+, an
# A600, an A3000) or an Alice that reports $23 (every AGA machine here)
# gets that build, not the cores' defaults ($20 and 1 MB; $22).
TOP_agnusecs2m := agnus_ecs
SRC_agnusecs2m := $(SRC_agnusecs)
PFX_agnusecs2m := Vagnus_ecs2m_chip
GEN_agnusecs2m := -GCHIP_ID=34 -GCHIP_RAM_512K=4

TOP_alice23 := agnus_alice
SRC_alice23 := $(SRC_alice)
PFX_alice23 := Vagnus_alice23
GEN_alice23 := -GCHIP_ID=35 -GCHIP_RAM_512K=4

# ...and all four pad layers, which is one more than there are cores:
# agnus8367_pins.sv is the original 8367, the part an A1000 has.
AGNUS_SUB := $(RTL)/rtl/agnus8367/agnus_fat.sv \
             $(RTL)/rtl/agnus8367/agnus8367.sv \
             $(RTL)/rtl/agnus8367/agnus_beam.sv \
             $(RTL)/rtl/agnus8367/agnus_copper.sv \
             $(RTL)/rtl/agnus8367/agnus_blitter.sv \
             $(RTL)/rtl/agnus8367/agnus_dma.sv \
             $(RTL)/rtl/agnus8367/agnus_bpldma.sv \
             $(RTL)/rtl/agnus8367/agnus_ptrdma.sv \
             $(RTL)/rtl/agnus8367/agnus_sprdma.sv

TOP_alicepins := agnus_alice_pins_wrap
SRC_alicepins := $(BUILD)/pinwrap/agnus_alice_pins_wrap.sv \
                 $(RTL)/rtl/agnus8367/agnus_alice_pins.sv \
                 $(RTL)/rtl/agnus8367/agnus_alice.sv $(AGNUS_SUB)

$(BUILD)/pinwrap/agnus_alice_pins_wrap.sv: \
		$(RTL)/rtl/agnus8367/agnus_alice_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< agnus_alice_pins $@

TOP_agnusecspins := agnus_ecs_pins_wrap
SRC_agnusecspins := $(BUILD)/pinwrap/agnus_ecs_pins_wrap.sv \
                    $(RTL)/rtl/agnus8367/agnus_ecs_pins.sv \
                    $(RTL)/rtl/agnus8367/agnus_ecs.sv $(AGNUS_SUB)

$(BUILD)/pinwrap/agnus_ecs_pins_wrap.sv: \
		$(RTL)/rtl/agnus8367/agnus_ecs_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< agnus_ecs_pins $@

TOP_alice23pins := agnus_alice_pins_wrap
SRC_alice23pins := $(SRC_alicepins)
PFX_alice23pins := Vagnus_alice23_pins_wrap
GEN_alice23pins := -GCHIP_ID=35 -GCHIP_RAM_512K=4

TOP_agnusecs2mpins := agnus_ecs_pins_wrap
SRC_agnusecs2mpins := $(SRC_agnusecspins)
PFX_agnusecs2mpins := Vagnus_ecs2m_pins_wrap
GEN_agnusecs2mpins := -GCHIP_ID=34 -GCHIP_RAM_512K=4

TOP_agnusfatpins := agnus_fat_pins_wrap
SRC_agnusfatpins := $(BUILD)/pinwrap/agnus_fat_pins_wrap.sv \
                    $(RTL)/rtl/agnus8367/agnus_fat_pins.sv $(AGNUS_SUB)

$(BUILD)/pinwrap/agnus_fat_pins_wrap.sv: \
		$(RTL)/rtl/agnus8367/agnus_fat_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< agnus_fat_pins $@

TOP_agnusocspins := agnus8367_pins_wrap
SRC_agnusocspins := $(BUILD)/pinwrap/agnus8367_pins_wrap.sv \
                    $(RTL)/rtl/agnus8367/agnus8367_pins.sv $(AGNUS_SUB)

$(BUILD)/pinwrap/agnus8367_pins_wrap.sv: \
		$(RTL)/rtl/agnus8367/agnus8367_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< agnus8367_pins $@

TOP_sprdma := agnus_sprdma
SRC_sprdma := $(RTL)/rtl/agnus8367/agnus_sprdma.sv

TOP_ptrdma := agnus_ptrdma
SRC_ptrdma := $(RTL)/rtl/agnus8367/agnus_ptrdma.sv

# THE COPPER AND THE BLITTER, each twice, because each takes the
# chip's ECS parameter (agnus8367.sv) and the bridge used to build
# both with the block's default -- which is OCS for the copper (so no
# ECS or AGA machine had the ECS CDANG) and ECS for the blitter (so an
# OCS machine had BLTSIZV and BLTSIZH). The defaults differ, which is
# why "build with the default" was wrong in both directions.
TOP_copper := agnus_copper
SRC_copper := $(RTL)/rtl/agnus8367/agnus_copper.sv
GEN_copper := -GECS=1

TOP_copperocs := agnus_copper
SRC_copperocs := $(RTL)/rtl/agnus8367/agnus_copper.sv
GEN_copperocs := -GECS=0
PFX_copperocs := Vagnus_copper_ocs

TOP_blitter := agnus_blitter
SRC_blitter := $(RTL)/rtl/agnus8367/agnus_blitter.sv
GEN_blitter := -GECS=1

TOP_blitterocs := agnus_blitter
SRC_blitterocs := $(RTL)/rtl/agnus8367/agnus_blitter.sv
GEN_blitterocs := -GECS=0
PFX_blitterocs := Vagnus_blitter_ocs

# ...and the A600's part, which answers /DTACK where the A1200's
# answers /DSACK: a 68000 bus and a 68020 one.
TOP_gayle600 := gayle_a600
SRC_gayle600 := $(RTL)/rtl/gayle/gayle_a600.sv \
                $(RTL)/rtl/gayle/gayle_pcmcia.sv

TOP_gayle := gayle
SRC_gayle := $(RTL)/rtl/gayle/gayle.sv \
             $(RTL)/rtl/gayle/gayle_pcmcia.sv

TOP_gaylepins := gayle_pins_wrap
SRC_gaylepins := $(BUILD)/pinwrap/gayle_pins_wrap.sv \
                 $(RTL)/rtl/gayle/gayle_pins.sv \
                 $(RTL)/rtl/gayle/gayle.sv \
                 $(RTL)/rtl/gayle/gayle_pcmcia.sv

$(BUILD)/pinwrap/gayle_pins_wrap.sv: $(RTL)/rtl/gayle/gayle_pins.sv \
                                     mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< gayle_pins $@

TOP_fatgary := fatgary
SRC_fatgary := $(RTL)/rtl/fatgary/fatgary.sv

TOP_ramsey := ramsey
SRC_ramsey := $(RTL)/rtl/ramsey/ramsey.sv

TOP_fatgarypins := fatgary_pins_wrap
SRC_fatgarypins := $(BUILD)/pinwrap/fatgary_pins_wrap.sv \
                   $(RTL)/rtl/fatgary/fatgary_pins.sv \
                   $(RTL)/rtl/fatgary/fatgary.sv

$(BUILD)/pinwrap/fatgary_pins_wrap.sv: \
		$(RTL)/rtl/fatgary/fatgary_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< fatgary_pins $@

TOP_ramseypins := ramsey_pins_wrap
SRC_ramseypins := $(BUILD)/pinwrap/ramsey_pins_wrap.sv \
                  $(RTL)/rtl/ramsey/ramsey_pins.sv \
                  $(RTL)/rtl/ramsey/ramsey.sv

$(BUILD)/pinwrap/ramsey_pins_wrap.sv: \
		$(RTL)/rtl/ramsey/ramsey_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< ramsey_pins $@

# The Zorro bus controllers: the A2000's Buster and the A3000 and
# A4000's Super Buster. Same job, two generations of bus.
# The A3000's bus transceiver: three buses, no registers.
TOP_bridgette := bridgette_8242
SRC_bridgette := $(RTL)/rtl/bridgette/bridgette_8242.sv

# ...and the A3000's FUNCTION, which is the other thing the name
# means: making /UDS and /LDS out of a 68030's SIZ and A0.
TOP_bridgefn := bridgette
SRC_bridgefn := $(RTL)/rtl/bridgette/bridgette.sv

TOP_bridgettepins := bridgette_8242_pins_wrap
SRC_bridgettepins := $(BUILD)/pinwrap/bridgette_8242_pins_wrap.sv \
                     $(RTL)/rtl/bridgette/bridgette_8242_pins.sv \
                     $(RTL)/rtl/bridgette/bridgette_8242.sv

$(BUILD)/pinwrap/bridgette_8242_pins_wrap.sv: \
		$(RTL)/rtl/bridgette/bridgette_8242_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< bridgette_8242_pins $@

TOP_bridgefnpins := bridgette_pins_wrap
SRC_bridgefnpins := $(BUILD)/pinwrap/bridgette_pins_wrap.sv \
                    $(RTL)/rtl/bridgette/bridgette_pins.sv \
                    $(RTL)/rtl/bridgette/bridgette.sv

$(BUILD)/pinwrap/bridgette_pins_wrap.sv: \
		$(RTL)/rtl/bridgette/bridgette_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< bridgette_pins $@

TOP_buster := buster
SRC_buster := $(RTL)/rtl/buster/buster.sv

TOP_busterpins := buster_pins_wrap
SRC_busterpins := $(BUILD)/pinwrap/buster_pins_wrap.sv \
                  $(RTL)/rtl/buster/buster_pins.sv \
                  $(RTL)/rtl/buster/buster.sv

$(BUILD)/pinwrap/buster_pins_wrap.sv: $(RTL)/rtl/buster/buster_pins.sv \
                                      mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< buster_pins $@

TOP_sbusterpins := superbuster_pins_wrap
SRC_sbusterpins := $(BUILD)/pinwrap/superbuster_pins_wrap.sv \
                   $(RTL)/rtl/superbuster/superbuster_pins.sv \
                   $(RTL)/rtl/superbuster/superbuster.sv \
                   $(RTL)/rtl/buster/buster.sv

$(BUILD)/pinwrap/superbuster_pins_wrap.sv: \
		$(RTL)/rtl/superbuster/superbuster_pins.sv mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< superbuster_pins $@

TOP_superbuster := superbuster
SRC_superbuster := $(RTL)/rtl/superbuster/superbuster.sv \
                   $(RTL)/rtl/buster/buster.sv

# ...and the same chip as the A590/A2091 card's: a 68000 bus, the
# other register map, the other CNTR bits.
TOP_dmac2091 := dmac
SRC_dmac2091 := $(RTL)/rtl/dmac/dmac.sv
GEN_dmac2091 := -GA3000=0
PFX_dmac2091 := Vdmac_2091

TOP_dmacpins := dmac_pins_wrap
SRC_dmacpins := $(BUILD)/pinwrap/dmac_pins_wrap.sv \
                $(RTL)/rtl/dmac/dmac_pins.sv \
                $(RTL)/rtl/dmac/dmac.sv

$(BUILD)/pinwrap/dmac_pins_wrap.sv: $(RTL)/rtl/dmac/dmac_pins.sv \
                                    mkpinwrap.py
	@mkdir -p $(dir $@)
	python3 mkpinwrap.py --tri1 $< dmac_pins $@

TOP_dmac := dmac_a3000
SRC_dmac := $(RTL)/rtl/dmac/dmac.sv \
            $(RTL)/rtl/dmac/dmac_a3000.sv

# THE PICASSO IV: a Zorro III card around retrochips' CL-GD5446, whose
# RTL is compiled from the submodule in place. Built twice: without a
# flash ROM (the autoconfig ROM bit clear) and with one. The C render of
# the chip's picture is retrochips' own, compiled from its shim with
# RETROCHIPS_GD5446_RENDER_ONLY (no verilated model in it).
RCRTL := $(RTL)/retrochips/rtl
GD5446_RTL := $(RCRTL)/gd5446/gd5446_blt.sv \
              $(RCRTL)/gd5446/gd5446_scan.sv \
              $(RCRTL)/gd5446/gd5446.sv
TOP_picasso4 := picasso4
SRC_picasso4 := $(GD5446_RTL) $(RTL)/rtl/picasso4/picasso4.sv
GEN_picasso4 := -GHAS_FLASH=0
TOP_picasso4flash := picasso4
PFX_picasso4flash := Vpicasso4flash
SRC_picasso4flash := $(SRC_picasso4)
GEN_picasso4flash := -GHAS_FLASH=1

$(BUILD)/gd5446_render.o: $(RTL)/retrochips/rtlbridge/gd5446_shim.cpp \
		$(RTL)/retrochips/rtlbridge/retrochips_gd5446.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -DRETROCHIPS_GD5446_RENDER_ONLY -I$(RTL)/retrochips/rtlbridge -c $< -o $@

LIB     := $(BUILD)/libamigachips.a
SHIMS   := $(foreach c,$(SHIMS_L),$(BUILD)/$(c)_shim.o) $(BUILD)/models.o $(BUILD)/gd5446_render.o

# THE CLASS NAME, which is not always V<top module>: the same module
# built with different parameters is a different model and goes in its
# own directory, but verilator would give both the same class -- and
# two of them in one library is a duplicate symbol in the HOST's link,
# where nobody will know what it means. PFX_<model> gives the second
# one a name of its own. agnus_beam is built twice, OCS and ECS.
pfx     = $(if $(PFX_$(1)),$(PFX_$(1)),V$(TOP_$(1)))
MODELS  := $(foreach c,$(MODELS_L),$(BUILD)/$(c)/$(call pfx,$(c)).h)

# The models a shim includes, and the -I flags that follow from them.
mods    = $(if $(MOD_$(1)),$(MOD_$(1)),$(1))
modhdrs = $(foreach m,$(call mods,$(1)),$(BUILD)/$(m)/$(call pfx,$(m)).h)
modincs = $(foreach m,$(call mods,$(1)),-I$(BUILD)/$(m))

all: $(LIB)

# ---- one verilated model per chip --------------------------------------

define MODEL_rule
# Makefile IS a prerequisite: the -G parameters are in it, and a model
# built with different ones is a different model. Leaving it out cost an
# afternoon of a chip that would not rebuild.
$(BUILD)/$(1)/$(call pfx,$(1)).h: $(SRC_$(1)) Makefile
	@mkdir -p $(BUILD)/$(1)
	$(VERILATOR) $(VFLAGS) $(GEN_$(1)) --Mdir $(BUILD)/$(1) \
		--prefix $(call pfx,$(1)) \
		--top-module $(TOP_$(1)) $(SRC_$(1))
	$(MAKE) -C $(BUILD)/$(1) -f $(call pfx,$(1)).mk
endef
$(foreach m,$(MODELS_L),$(eval $(call MODEL_rule,$(m))))

# THE CENSUS, which is not a chip: see amigachips_models.h. Every
# shim notes the model it builds, and a host that sets
# AMIGACHIPS_TRACE gets the list -- which is how `make census`
# measures what qemu-amiga actually reaches.
$(BUILD)/models.o: models.cpp amigachips_models.h
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -I. -c $< -o $@

define SHIM_rule
$(BUILD)/$(1)_shim.o: $(1)_shim.cpp amigachips_$(1).h amigachips_models.h \
		$(call modhdrs,$(1))
	$(CXX) $(CXXFLAGS) -I. -I$(RTL)/retrochips/rtlbridge $(call modincs,$(1)) -I$(VINC) -I$(VINC)/vltstd \
		-c $$< -o $$@
endef
$(foreach c,$(SHIMS_L),$(eval $(call SHIM_rule,$(c))))

# THE VERILATED RUNTIME GOES IN THE LIBRARY, and it is verilator's own
# build of it rather than a second compile of verilated.cpp: the runtime
# is two objects, not one, and linking only the first gives an undefined
# VlThreadPool at the far end -- in the HOST's link, where nobody will
# know what it means. A host that links this should need nothing from
# verilator, not even its include directory.
$(LIB): $(SHIMS) $(MODELS)
	rm -f $@
	rm -rf $(BUILD)/ar
	mkdir -p $(BUILD)/ar
	set -e; for c in $(MODELS_L); do \
		mkdir -p $(BUILD)/ar/$$c; \
		(cd $(BUILD)/ar/$$c && ar x ../../$$c/*__ALL.a); \
	done
	ar rcs $@ $(SHIMS) $(BUILD)/ar/*/*.o \
		$(BUILD)/$(firstword $(MODELS_L))/verilated.o \
		$(BUILD)/$(firstword $(MODELS_L))/verilated_threads.o
	@echo "built $@"

# ---- the bridge's own smoke tests ---------------------------------------
#
# Not a substitute for tb/, which is where the chips are actually
# checked: these only say the LIBRARY works -- that a host driving it
# the way an emulator does gets the behaviour the chip has. Each one
# tests the things a host gets wrong, and every one of those looks like
# "the chip is dead" from inside an emulator.

TESTS := $(foreach c,$(SHIMS_L),$(BUILD)/test_$(c))

# THE SURVEY, counted rather than claimed: every module in rtl/
# against what the build actually compiles. See survey.py, and
# README.md for what the columns mean.
.PHONY: survey
survey:
	@python3 survey.py

# A WAY TO ASK MAKE WHAT A VARIABLE IS, which is how survey.py gets
# the source list of each model without parsing this file: $(RTL),
# $(SRC_cia) and the generated pad wrapper are all expanded here.
print-%:
	@echo '$($*)'

# THE CENSUS: how many of these models does the EMULATOR build? That
# is not what `survey` counts -- see census.sh and
# amigachips_models.h.
.PHONY: census
census:
	@./census.sh

# THE PAD LAYERS, all of them, driven from C: padcheck.sh generates a
# host-side driver per layer and reports how many of each chip's pins
# carry the host's value. Separate from `check` because it verilates
# 22 more models and takes a few minutes.
.PHONY: pads
pads:
	@./padcheck.sh

check: $(TESTS)
	@set -e; for t in $(TESTS); do $$t; done

$(BUILD)/test_%: test_%.c $(LIB)
	$(CC) $(CFLAGS) -I. $< $(LIB) -lstdc++ -lm -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all check clean
