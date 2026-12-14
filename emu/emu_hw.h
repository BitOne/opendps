#ifndef __EMU_HW_H__
#define __EMU_HW_H__
#include <stdint.h>
#include <stdbool.h>
extern uint32_t emu_vin_mv;
extern uint32_t emu_load_mohm;
extern volatile uint64_t emu_ticks_ms;
bool emu_output_enabled(void);
void emu_get_output(uint32_t *vout_mv, uint32_t *iout_ma, uint32_t *ilimit_ma, bool *cc);
bool emu_display_save_ppm(const char *path);
void emu_poll(void);
#endif
