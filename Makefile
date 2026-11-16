# amigachips - recreations of the Amiga custom chips.
#
#   make check      every testbench (this is the one to run)
#   make lint       Verilator -Wall over every chip
#   make mutants    put known bugs back and require a failure
#   make area       yosys cell counts per chip
#   make clean
#
# Nothing here needs a vendor toolchain. Everything runs with verilator
# and yosys, both of which are packaged.
#
# SPDX-License-Identifier: GPL-2.0-only

VERILATOR ?= verilator
YOSYS     ?= yosys

VFLAGS := --cc --exe --build -j 0 -O2 --x-assign fast --x-initial fast
VINC   := -Irtl/common -Irtl/cia8520 -Irtl/gary5719 -Irtl/paula8364
VLT    := rtl/amigachips.vlt

COMMON := rtl/common/ac_edge.sv

# The 8520's core, without the pad layer. cia8520_pins.sv is excluded
# from the simulation builds because its tristates are the one thing
# Verilator cannot model honestly; it is covered by lint and synthesis.
CIA_CORE := rtl/cia8520/cia8520.sv \
            rtl/cia8520/cia8520_timer.sv \
            rtl/cia8520/cia8520_tod.sv \
            rtl/cia8520/cia8520_sp.sv \
            rtl/cia8520/cia8520_int.sv
CIA_BUS  := $(CIA_CORE) rtl/cia8520/cia8520_bus.sv
CIA_ALL  := $(CIA_BUS) rtl/cia8520/cia8520_pins.sv

GARY_CORE := rtl/gary5719/gary5719.sv
GARY_ALL  := $(GARY_CORE) rtl/gary5719/gary5719_pins.sv

# Paula is being built block by block; see doc/paula8364.md for which
# blocks exist. There is no pin wrapper until the whole chip does.
PAULA_INT   := rtl/paula8364/paula_int.sv
PAULA_AUDIO := rtl/paula8364/paula_audio.sv rtl/paula8364/paula_audio_channel.sv

.PHONY: all check lint mutants area clean \
        check-cia8520 check-cia8520-bus check-cia8520-mutants \
        check-gary5719 check-gary5719-mutants \
        check-paula-int check-paula-int-mutants \
        check-paula-audio check-paula-audio-mutants

all: check

check: lint check-cia8520 check-cia8520-bus check-gary5719 \
       check-paula-int check-paula-audio
	@echo "amigachips: all checks passed"

# ---- lint --------------------------------------------------------------
#
# Every chip is linted at its top AND at its pin wrapper, because the
# wrapper is the only place some signals are used and an unused-signal
# warning there is a real disconnection.
lint:
	@$(VERILATOR) --lint-only -Wall $(VINC) --top-module cia8520 \
		$(VLT) $(COMMON) $(CIA_CORE)
	@$(VERILATOR) --lint-only -Wall $(VINC) --top-module cia8520_pins \
		$(VLT) $(COMMON) $(CIA_ALL)
	@$(VERILATOR) --lint-only -Wall $(VINC) --top-module gary5719 \
		$(VLT) $(GARY_CORE)
	@$(VERILATOR) --lint-only -Wall $(VINC) --top-module gary5719_pins \
		$(VLT) $(GARY_ALL)
	@$(VERILATOR) --lint-only -Wall $(VINC) --top-module paula_int \
		$(VLT) $(PAULA_INT)
	@$(VERILATOR) --lint-only -Wall $(VINC) --top-module paula_audio \
		$(VLT) $(PAULA_AUDIO)
	@echo "lint: clean"

# ---- the 8520 ----------------------------------------------------------
check-cia8520:
	@rm -rf obj_cia8520
	@$(VERILATOR) $(VFLAGS) $(VINC) -Mdir obj_cia8520 --top-module cia8520 \
		$(VLT) $(COMMON) $(CIA_CORE) tb/tb_cia8520.cpp > /dev/null
	@./obj_cia8520/Vcia8520

check-cia8520-bus:
	@rm -rf obj_cia8520_bus
	@$(VERILATOR) $(VFLAGS) $(VINC) -Mdir obj_cia8520_bus --top-module cia8520_bus \
		$(VLT) $(COMMON) $(CIA_BUS) tb/tb_cia8520_bus.cpp > /dev/null
	@./obj_cia8520_bus/Vcia8520_bus

# ---- Gary --------------------------------------------------------------
check-gary5719:
	@rm -rf obj_gary5719
	@$(VERILATOR) $(VFLAGS) $(VINC) -Mdir obj_gary5719 --top-module gary5719 \
		$(VLT) $(GARY_CORE) tb/tb_gary5719.cpp > /dev/null
	@./obj_gary5719/Vgary5719

# ---- Paula -------------------------------------------------------------
check-paula-int:
	@rm -rf obj_paula_int
	@$(VERILATOR) $(VFLAGS) $(VINC) -Mdir obj_paula_int --top-module paula_int \
		$(VLT) $(PAULA_INT) tb/tb_paula_int.cpp > /dev/null
	@./obj_paula_int/Vpaula_int

check-paula-audio:
	@rm -rf obj_paula_audio
	@$(VERILATOR) $(VFLAGS) $(VINC) -Mdir obj_paula_audio --top-module paula_audio \
		$(VLT) $(PAULA_AUDIO) tb/tb_paula_audio.cpp > /dev/null
	@./obj_paula_audio/Vpaula_audio

# ---- mutation testing --------------------------------------------------
#
# Not part of `make check`: it rebuilds the design once per mutation and
# takes about a minute. Run it after changing a chip or its testbench --
# it is what tells you the testbench can still fail.
mutants: check-cia8520-mutants check-gary5719-mutants \
         check-paula-int-mutants check-paula-audio-mutants

check-cia8520-mutants:
	@./tb/mutants-cia8520.sh

check-gary5719-mutants:
	@./tb/mutants-gary5719.sh

check-paula-int-mutants:
	@./tb/mutants-paula-int.sh

check-paula-audio-mutants:
	@./tb/mutants-paula-audio.sh

# ---- area --------------------------------------------------------------
#
# Generic synthesis, so the numbers are cell counts rather than LUTs for
# a particular part. Useful for "did that change cost anything", not for
# "will it fit".
area:
	@echo "=== 8520 CIA ==="
	@$(YOSYS) -q -p "read_verilog -sv $(COMMON) $(CIA_CORE); \
		synth -top cia8520; tee -o /dev/stdout stat"
	@echo "=== 5719 Gary ==="
	@$(YOSYS) -q -p "read_verilog -sv $(GARY_CORE); \
		synth -top gary5719; tee -o /dev/stdout stat"
	@echo "=== Paula: interrupt controller ==="
	@$(YOSYS) -q -p "read_verilog -sv $(PAULA_INT); \
		synth -top paula_int; tee -o /dev/stdout stat"
	@echo "=== Paula: audio ==="
	@$(YOSYS) -q -p "read_verilog -sv $(PAULA_AUDIO); \
		synth -top paula_audio; tee -o /dev/stdout stat"

clean:
	rm -rf obj_* *.log
