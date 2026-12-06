#ifndef __EMU_DAC_H__
#define __EMU_DAC_H__
#include <stdint.h>
/** Emulated DAC data holding registers, written by pwrctl.c through the
 *  libopencm3 style DAC_DHR12Rx(DAC1) register macros.
 *  Channel 1 drives V_out, channel 2 drives I_limit. */
extern volatile uint32_t emu_dac_dhr12r1;
extern volatile uint32_t emu_dac_dhr12r2;
#define DAC1 0
#define DAC_DHR12R1(dac) emu_dac_dhr12r1
#define DAC_DHR12R2(dac) emu_dac_dhr12r2
#endif
