/*
 * Emulated DPS hardware. The power stage is modelled from what the firmware
 * actually programs: the two DAC registers and the output enable GPIO (PB11,
 * active low). The model uses the model's factory calibration constants from
 * dps-model.h, independently of the coefficients the firmware holds, so it acts
 * as an oracle for "what voltage would come out of the terminals".
 * MIT License, part of the OpenDPS emulator.
 */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "dps-model.h"
#include "dac.h"
#include "gpio.h"
#include "hw.h"
#include "emu_hw.h"
#include "pwrctl.h"
#include "event.h"

volatile uint16_t emu_gpio_odr[3] = { 0, GPIO11, 0 }; /** Output off at reset */
uint32_t emu_vin_mv = 32000;   /** Input supply voltage */
uint32_t emu_load_mohm = 0;    /** Resistive load in milliohm, 0 = open terminals */
static uint8_t backlight;
void (*funcgen_tick)(void);
void fg_noop(void) {}

bool emu_output_enabled(void)
{
    return (emu_gpio_odr[GPIOB] & GPIO11) == 0;
}

static float dac_to_mv(uint32_t dac) { float v = (dac - V_DAC_C) / V_DAC_K; return v < 0 ? 0 : v; }
static float dac_to_ma(uint32_t dac) { float i = (dac - A_DAC_C) / A_DAC_K; return i < 0 ? 0 : i; }

void emu_get_output(uint32_t *vout_mv, uint32_t *iout_ma, uint32_t *ilimit_ma, bool *cc)
{
    float vset = dac_to_mv(emu_dac_dhr12r1);
    float ilim = dac_to_ma(emu_dac_dhr12r2);
    float vmax = emu_vin_mv / VIN_VOUT_RATIO;
    float v = 0, i = 0;
    bool limited = false;
    if (vset > vmax)
        vset = vmax; /** The buck converter cannot output more than its input allows */
    if (emu_output_enabled()) {
        v = vset;
        if (emu_load_mohm) {
            i = v * 1000.0f / emu_load_mohm;
            if (i > ilim) {
                i = ilim;
                v = ilim * emu_load_mohm / 1000.0f;
                limited = true;
            }
        }
    }
    *vout_mv = (uint32_t) (v + 0.5f);
    *iout_ma = (uint32_t) (i + 0.5f);
    *ilimit_ma = (uint32_t) (ilim + 0.5f);
    *cc = limited;
}

static uint16_t to_raw(float value, float k, float c)
{
    float raw = (value - c) / k + 0.5f;
    if (raw < 0) return 0;
    if (raw > 4095) return 4095;
    return (uint16_t) raw;
}

void hw_init(void) {}

void hw_get_adc_values(uint16_t *i_out_raw, uint16_t *v_in_raw, uint16_t *v_out_raw)
{
    uint32_t v, i, ilim;
    bool cc;
    emu_get_output(&v, &i, &ilim, &cc);
    *i_out_raw = i ? to_raw(i, A_ADC_K, A_ADC_C) : 0;
    *v_out_raw = v ? to_raw(v, V_ADC_K, V_ADC_C) : 0;
    *v_in_raw = to_raw(emu_vin_mv, VIN_ADC_K, VIN_ADC_C);
}

void hw_enable_backlight(uint8_t brightness) { backlight = brightness; }
void hw_set_backlight(uint8_t brightness) { backlight = brightness; }
uint8_t hw_get_backlight(void) { return backlight; }
uint16_t hw_get_itrig_ma(void) { return 0; }
uint16_t hw_get_vtrig_mv(void) { return 0; }
bool hw_sel_button_pressed(void) { return false; }
void hw_set_voltage_dac(uint16_t v_dac) { emu_dac_dhr12r1 = v_dac; }
void hw_set_current_dac(uint16_t i_dac) { emu_dac_dhr12r2 = i_dac; }
void hw_set_baudrate(uint32_t baud) { (void) baud; }
void hw_print_ticks(void) {}
uint32_t cur_time_us(void) { return 0; }

/** Mirrors the over current check of the real ADC ISR (hw.c) */
static void emu_adc_isr(void)
{
    uint16_t i_raw, vin_raw, vout_raw;
    hw_get_adc_values(&i_raw, &vin_raw, &vout_raw);
    if (pwrctl_i_limit_raw && i_raw > pwrctl_i_limit_raw && pwrctl_vout_enabled()) {
        pwrctl_enable_vout(false);
        event_put(event_ocp, 0);
    }
}

/** Called by the main loop whenever the event queue is empty */
void hw_longpress_check(void)
{
    emu_adc_isr();
    emu_poll();
}
