# rtlbridge - the chips, as libraries an emulator can link.
#
#   make                 build every bridge library into build/
#   make check           build and run the bridge's own smoke tests
#   make clean
#
# WHY THIS EXISTS. Everything else in this repo is checked by testbenches
# this project wrote, which is the weakest kind of evidence there is: a
# testbench and a core written by the same hand agree about the same
# misunderstanding. These libraries let an EMULATOR drive the RTL
# instead -- qemu-amiga's `mos8520` device calls amigachips_cia.h and
# the chip that answers is rtl/cia8520/cia8520.sv -- so the testbench
# becomes Kickstart, and the bar becomes "does the machine boot".
#
# The output is a plain static library plus a C header, so the host
# needs neither verilator nor C++ knowledge, only -lstdc++.
#
# SPDX-License-Identifier: GPL-2.0-only

VERILATOR ?= verilator
RTL       := ..
BUILD     := build

VERILATOR_ROOT ?= $(shell $(VERILATOR) --getenv VERILATOR_ROOT)
VINC           := $(VERILATOR_ROOT)/include

VFLAGS := --cc -O2 --x-assign fast --x-initial fast \
          -Wall -Wno-fatal \
          -I$(RTL)/rtl/common -I$(RTL)/rtl/cia8520 \
          $(RTL)/rtl/amigachips.vlt

CXXFLAGS ?= -O2 -g -fPIC -std=c++17
CFLAGS   ?= -O2 -g -Wall

CIA_SRC := $(RTL)/rtl/common/ac_edge.sv \
           $(RTL)/rtl/cia8520/cia8520.sv \
           $(RTL)/rtl/cia8520/cia8520_timer.sv \
           $(RTL)/rtl/cia8520/cia8520_tod.sv \
           $(RTL)/rtl/cia8520/cia8520_sp.sv \
           $(RTL)/rtl/cia8520/cia8520_int.sv

all: $(BUILD)/libamigachips_cia.a

# ---- the 8520 ----------------------------------------------------------

$(BUILD)/cia/Vcia8520.h: $(CIA_SRC)
	@mkdir -p $(BUILD)/cia
	$(VERILATOR) $(VFLAGS) --Mdir $(BUILD)/cia --top-module cia8520 $(CIA_SRC)
	$(MAKE) -C $(BUILD)/cia -f Vcia8520.mk

$(BUILD)/cia_shim.o: cia_shim.cpp amigachips_cia.h $(BUILD)/cia/Vcia8520.h
	$(CXX) $(CXXFLAGS) -I. -I$(BUILD)/cia -I$(VINC) -I$(VINC)/vltstd \
		-c $< -o $@

# THE VERILATED RUNTIME GOES IN THE LIBRARY, and it is verilator's own
# build of it rather than a second compile of verilated.cpp: the runtime
# is two objects, not one, and linking only the first gives an undefined
# VlThreadPool at the far end -- in the HOST's link, where nobody will
# know what it means. A host that links this should need nothing from
# verilator, not even its include directory.
$(BUILD)/libamigachips_cia.a: $(BUILD)/cia_shim.o $(BUILD)/cia/Vcia8520.h
	rm -f $@
	rm -rf $(BUILD)/ar
	mkdir -p $(BUILD)/ar && cd $(BUILD)/ar && \
		ar x ../cia/Vcia8520__ALL.a
	ar rcs $@ $(BUILD)/cia_shim.o $(BUILD)/ar/*.o \
		$(BUILD)/cia/verilated.o $(BUILD)/cia/verilated_threads.o
	@echo "built $@"

# ---- the bridge's own smoke test ---------------------------------------
#
# Not a substitute for tb/tb_cia8520.cpp, which is where the chip is
# actually checked: this only says the LIBRARY works -- that a register
# written through the C interface reads back, that a timer counts PHI2
# ticks at the rate the host asked for, and that the interrupt line
# comes back as "pulling low". A host that gets those three wrong sees
# a chip that does nothing, and would waste a day in the emulator.

check: $(BUILD)/test_cia
	$(BUILD)/test_cia

$(BUILD)/test_cia: test_cia.c $(BUILD)/libamigachips_cia.a
	$(CC) $(CFLAGS) -I. $< $(BUILD)/libamigachips_cia.a -lstdc++ -lm -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all check clean
