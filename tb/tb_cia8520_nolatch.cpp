// tb_cia8520_nolatch.cpp - tb_cia8520.cpp against the core built with
// TOD_LATCH=0 (see rtl/cia8520/cia8520_tod.sv). Every check of the chip's
// other behaviour must still pass; only the TOD read freeze differs.
#define CIA_NOLATCH 1
#include "tb_cia8520.cpp"
