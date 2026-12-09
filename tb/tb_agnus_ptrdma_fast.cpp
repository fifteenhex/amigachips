// tb_agnus_ptrdma_fast.cpp - tb_agnus_ptrdma.cpp against the pointers
// built with AUD_LC_AT_ON, a fast CPU's loop pointer (see
// rtl/agnus8367/agnus_ptrdma.sv). Every check of the chip's own
// behaviour must still pass; only the AUDxLC-before-the-slot case differs.
#define AGNUS_PTRDMA_FAST 1
#include "tb_agnus_ptrdma.cpp"
