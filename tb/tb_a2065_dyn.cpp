// tb_a2065_dyn.cpp - tb_a2065.cpp against the card built with SERIAL_DYN=1:
// the AutoConfig serial number (the Ethernet address's low 24 bits) is the
// `serial_in` input, which smol68k's host writes per card. Every other
// check must still pass; the last section is the one that differs.
// SPDX-License-Identifier: GPL-2.0-or-later
#define A2065_DYN 1
#include "tb_a2065.cpp"
