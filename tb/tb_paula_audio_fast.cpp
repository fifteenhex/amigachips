// tb_paula_audio_fast.cpp - tb_paula_audio.cpp against Paula's audio
// built with DMAOFF_RESTART, a fast CPU's DMA wait (see
// rtl/paula8364/paula_audio_channel.sv). Every check of the chip's own
// behaviour must still pass; only the DMA-off-and-on case differs.
#define PAULA_AUDIO_FAST 1
#include "tb_paula_audio.cpp"
