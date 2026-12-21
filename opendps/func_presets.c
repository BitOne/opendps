/*
 * The MIT License (MIT)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */

/*
 * Presets screen: the output voltage comes from a fixed list instead of being
 * dialed in, so the right voltage is always one click away and the wrong one
 * is hard to get by accident.
 *
 * The grid shows every preset as a small icon, with the selected one framed
 * and its name and voltage below. SET opens the selected preset: it fills the
 * screen with a big icon, its voltage and its current.
 *
 *  - Encoder, on the grid: move through the presets.
 *  - SET: open the selected preset, or go back to the grid. Refused while the
 *    output is on.
 *  - Encoder, in an open preset with the output off: change the current limit
 *    (and the voltage, for the Custom preset only). Press the encoder to move
 *    to the next digit. Nothing happens while the output is on, so a knock on
 *    the knob cannot change a setting.
 *  - M1 / M2: jump to the first / second preset, in the grid or in the open
 *    preset. If the output is on it is switched off first.
 *  - ON/OFF: switch the output on, only in an open preset. Refused when the
 *    input supply is too low for the preset voltage.
 *
 * A preset can have a voltage range instead of a fixed voltage: it then gives
 * as much as the input supply allows, up to its maximum. The voltage is picked
 * when the output is switched on and stays fixed until it is switched off.
 *
 * The current limit is a constant current limit, as in the stock CC mode: the
 * output holds the current at the limit and the voltage drops, shown by the
 * current turning yellow and a CURRENT LIMITED message. Limits are kept per
 * preset, along with the Custom voltage, in flash. The selected preset is not
 * saved: the unit always starts on the first preset, so switching on another
 * preset writes nothing to flash.
 */

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "func_presets.h"
#include "gfx-presets.h"
#include "gfx-preset_icons.h"
#include "font-label.h"
#include "font-full_small.h"
#include "font-meter_medium.h"
#include "hw.h"
#include "tft.h"
#include "uui.h"
#include "uui_number.h"
#include "opendps.h"
#include "dbg_printf.h"
#include "mini-printf.h"
#include "dps-model.h"
#include "ili9163c.h"

typedef struct {
    const char *name;   /** Upper case letters, digits, '.', '/', '-' and space */
    uint32_t mv;        /** Output voltage, ignored for the Custom preset */
    uint32_t min_mv;
    uint32_t ma;        /** Default current limit */
    uint16_t color;
    const uint8_t *icon; /** 48x48, 2 bits per pixel, see gen_preset_icons.py */
    const uint8_t *small_icon;
} preset_t;

#define MA(x) ((x) < CONFIG_DPS_MAX_CURRENT ? (x) : CONFIG_DPS_MAX_CURRENT)

/** The presets. M1 selects the first one, M2 the second, Custom must be last. */
static const preset_t presets[] = {
    { "CHARGER",    12000,     0, MA(3000), ORANGE,  gfx_icon_charger,   gfx_icon_charger_small },
    { "PINECIL",    19000, 12000, MA(3500), MAGENTA, gfx_icon_soldering, gfx_icon_soldering_small },
    { "LIPO 1S",     4200,     0, MA(2000), CYAN,    gfx_icon_lipo1,     gfx_icon_lipo1_small },
    { "LIPO 2S",     8400,     0, MA(2000), CYAN,    gfx_icon_lipo2,     gfx_icon_lipo2_small },
    { "LIPO 3S",    12600,     0, MA(2000), CYAN,    gfx_icon_lipo3,     gfx_icon_lipo3_small },
    { "LIPO 4S",    16800,     0, MA(2000), CYAN,    gfx_icon_lipo4,     gfx_icon_lipo4_small },
    { "5V LOGIC",    5000,     0, MA(1000), GREEN,   gfx_icon_chip5v,    gfx_icon_chip5v_small },
    { "3.3V LOGIC",  3300,     0, MA(500),  YELLOW,  gfx_icon_chip3v3,   gfx_icon_chip3v3_small },
    { "CUSTOM",         0,     0, MA(500),  WHITE,   gfx_icon_custom,    gfx_icon_custom_small },
};

#define NUM_PRESETS    (sizeof(presets) / sizeof(presets[0]))
#define PRESET_CUSTOM  (NUM_PRESETS - 1)
#define PRESET_M1      (0)
#define PRESET_M2      (1)
#define DEFAULT_CUSTOM_MV (5000)

/** Flash (past) units */
#define SCREEN_ID       (6)
#define PAST_CUSTOM_MV  ((SCREEN_ID << 24) | 0x01)
#define PAST_ILIMIT(i)  ((SCREEN_ID << 24) | (0x10 + (i)))

/** Layout */
#define SCREEN_W    (128)
#define Y_ICON      (1)
#define X_ICON      ((SCREEN_W - PRESET_ICON_SIZE) / 2)
#define Y_BAR       (Y_ICON + PRESET_ICON_SIZE + 3)
#define H_BAR       (3)
#define Y_NAME      (Y_BAR + H_BAR + 4)
#define Y_VALUES    (Y_NAME + FONT_LABEL_MAX_GLYPH_HEIGHT + 4)
#define X_VOLTAGE   (63)    /** Right edge of the voltage */
#define X_CURRENT   (126)   /** Right edge of the current */
#define Y_MESSAGE   (Y_VALUES + FONT_METER_MEDIUM_MAX_GLYPH_HEIGHT + 3)
#define MESSAGE_MS  (2000)
#define GRID_COLS   (3)
#define GRID_X      (6)
#define GRID_PITCH_X (42)
#define GRID_PITCH_Y (33)
#define LIMIT_MARGIN_MA (30)   /** Current within this of the limit... */
#define LIMIT_SAG_MV    (150)  /** ...and voltage this far below the setting: limiting */

static uint8_t cur;                         /** Selected preset */
static int32_t ilimit[NUM_PRESETS];         /** Current limit per preset */
static int32_t custom_mv = DEFAULT_CUSTOM_MV;
static uint32_t vmax;                       /** Max output voltage given V_in */
static uint32_t out_mv;
static uint32_t was_available;
static uint32_t info_mv;
static void (*number_draw)(ui_item_t *item);
static bool opened;
static uint64_t message_until;              /** Temporary message expiry, 0 = none */
static bool limiting;                       /** Output held at the current limit */

static void voltage_changed(ui_number_t *item);
static void current_changed(ui_number_t *item);
static void presets_enable(bool enable);
static void presets_tick(void);
static void presets_activated(void);
static bool presets_handle_event(event_t event);
static void past_save(past_t *past);
static void past_restore(past_t *past);
static set_param_status_t set_parameter(char *name, char *value);
static set_param_status_t get_parameter(char *name, char *value, uint32_t value_len);

ui_number_t presets_voltage = {
    {
        .type = ui_item_number,
        .id = 60,
        .x = X_VOLTAGE,
        .y = Y_VALUES,
        .can_focus = true,
    },
    .font_size = FONT_METER_MEDIUM,
    .alignment = ui_text_right_aligned,
    .pad_dot = false,
    .color = WHITE,
    .value = 0,
    .min = 0,
    .max = 0,
    .si_prefix = si_milli,
    .num_digits = 2,
    .num_decimals = 2,
    .unit = unit_volt,
    .changed = &voltage_changed,
};

ui_number_t presets_current = {
    {
        .type = ui_item_number,
        .id = 61,
        .x = X_CURRENT,
        .y = Y_VALUES,
        .can_focus = true,
    },
    .font_size = FONT_METER_MEDIUM,
    .alignment = ui_text_right_aligned,
    .pad_dot = false,
    .color = WHITE,
    .value = 0,
    .min = 0,
    .max = CONFIG_DPS_MAX_CURRENT,
    .si_prefix = si_milli,
    .num_digits = CURRENT_DIGITS,
    .num_decimals = 2, /** 10 mA resolution leaves room for the voltage */
    .unit = unit_ampere,
    .changed = &current_changed,
};

ui_screen_t presets_screen = {
    .id = SCREEN_ID,
    .name = "presets",
    .icon_data = (uint8_t *) gfx_presets,
    .icon_data_len = sizeof(gfx_presets),
    .icon_width = GFX_PRESETS_WIDTH,
    .icon_height = GFX_PRESETS_HEIGHT,
    .activated = &presets_activated,
    .deactivated = NULL,
    .enable = &presets_enable,
    .past_save = &past_save,
    .past_restore = &past_restore,
    .tick = &presets_tick,
    .set_parameter = &set_parameter,
    .get_parameter = &get_parameter,
    .handle_event = &presets_handle_event,
    .num_items = 2,
    .parameters = {
        { .name = "preset", .unit = unit_none, .prefix = si_none },
        { .name = "voltage", .unit = unit_volt, .prefix = si_milli },
        { .name = "current", .unit = unit_ampere, .prefix = si_milli },
        { .name = {'\0'} },
    },
    .items = { (ui_item_t*) &presets_voltage, (ui_item_t*) &presets_current }
};

/****************************************************************************
 * Helpers
 */

static bool output_enabled(void)
{
    return presets_screen.is_enabled;
}

/** The voltage a preset would give now. A preset with a min_mv gives as much
 *  as the input allows, in 100 mV steps, between min_mv and mv. */
static uint32_t preset_target_mv(uint8_t idx)
{
    if (idx == PRESET_CUSTOM) {
        return (uint32_t) custom_mv;
    }
    if (presets[idx].min_mv && vmax < presets[idx].mv) {
        uint32_t mv = vmax / 100 * 100;
        return mv > presets[idx].min_mv ? mv : presets[idx].min_mv;
    }
    return presets[idx].mv;
}

/** The voltage of a preset: the one set while the output is on, so a sagging
 *  input does not change it, else the one it would give now */
static uint32_t preset_mv(uint8_t idx)
{
    return idx == cur && output_enabled() ? out_mv : preset_target_mv(idx);
}

static bool preset_available(uint8_t idx)
{
    return (presets[idx].min_mv ? presets[idx].min_mv : preset_mv(idx)) <= vmax;
}

static ui_number_t *focused_item(void)
{
    if (presets_voltage.ui.has_focus) {
        return &presets_voltage;
    } else if (presets_current.ui.has_focus) {
        return &presets_current;
    }
    return NULL;
}

/** Draw text, handling spaces, and blank the rest of the line up to clear_to */
static uint32_t draw_text(tft_font_size_t font, const char *str, uint32_t x, uint32_t y, uint32_t h, uint16_t color, uint32_t clear_to)
{
    uint8_t spacing = tft_get_glyph_spacing(font);
    for (; str && *str; str++) {
        uint32_t gw, gh;
        tft_get_glyph_metrics(font, *str, &gw, &gh);
        if (*str == ' ' || gw == 0) {
            gw = 4;
            tft_fill(x, y, gw + spacing, h, BLACK);
        } else {
            (void) tft_putch(font, *str, x, y, gw, h, color, false);
            tft_fill(x + gw, y, spacing, h, BLACK);
        }
        x += gw + spacing;
    }
    if (clear_to > x) {
        tft_fill(x, y, clear_to - x, h, BLACK);
    }
    return x;
}

static uint32_t text_width(tft_font_size_t font, const char *str)
{
    uint32_t w = 0;
    uint8_t spacing = tft_get_glyph_spacing(font);
    for (; str && *str; str++) {
        uint32_t gw, gh;
        tft_get_glyph_metrics(font, *str, &gw, &gh);
        w += (*str == ' ' || gw == 0 ? 4 : gw) + spacing;
    }
    return w ? w - spacing : 0;
}

/** tft_fill() sends colors as is, while glyph colors go through the color
 *  space conversion in tft.c: apply the same conversion here */
static uint16_t fill_color(uint16_t color)
{
#if COLORSPACE == 0
    return ((color & 0xF800) >> 11) | (color & 0x07E0) | ((color & 0x001F) << 11);
#else
    return color;
#endif
}

/** Draw a size x size, 2 bits per pixel icon tinted with color, one row at a time */
static void draw_icon(const uint8_t *mask, uint32_t size, uint32_t x0, uint32_t y0, uint16_t color)
{
    uint16_t shades[4], row[PRESET_ICON_SIZE];
    uint32_t r = color >> 11, g = (color >> 5) & 0x3f, b = color & 0x1f;
    for (uint32_t level = 0; level < 4; level++) {
        uint16_t c = fill_color((uint16_t) (((r * level / 3) << 11) | ((g * level / 3) << 5) | (b * level / 3)));
        shades[level] = (uint16_t) ((c >> 8) | (c << 8)); /** Sent high byte first */
    }
    for (uint32_t y = 0; y < size; y++) {
        const uint8_t *src = &mask[y * size / 4];
        for (uint32_t x = 0; x < size; x++) {
            row[x] = shades[(src[x / 4] >> (6 - 2 * (x % 4))) & 3];
        }
        tft_blit(row, size, 1, x0, y0 + y);
    }
}

/** Bar under the name: one dot per preset when off, a solid bar when on */
static void draw_bar(void)
{
    const uint32_t dot_w = 6, pitch = 10;
    uint16_t color = fill_color(presets[cur].color);
    if (output_enabled()) {
        tft_fill(0, Y_BAR, SCREEN_W, H_BAR, color);
    } else {
        uint32_t x0 = (SCREEN_W - (NUM_PRESETS * pitch - (pitch - dot_w))) / 2;
        tft_fill(0, Y_BAR, SCREEN_W, H_BAR, BLACK);
        for (uint32_t i = 0; i < NUM_PRESETS; i++) {
            tft_fill(x0 + i * pitch, Y_BAR, dot_w, H_BAR, i == cur ? color : DARKGREY);
        }
    }
}

/** True when the grid is shown */
static bool in_overview(void)
{
    return !opened;
}

/** One bit per preset, set when the input is high enough for it */
static uint32_t available_mask(void)
{
    uint32_t mask = 0;
    for (uint8_t i = 0; i < NUM_PRESETS; i++) {
        if (preset_available(i)) {
            mask |= 1u << i;
        }
    }
    return mask;
}

/** Draw the voltage and current items, except on the overview where they are hidden */
static void number_item_draw(ui_item_t *item)
{
    if (!in_overview()) {
        number_draw(item);
    }
}

/** Draw the frame around one preset of the overview grid */
static void draw_grid_frame(uint8_t idx, uint16_t color)
{
    uint32_t x = GRID_X + (idx % GRID_COLS) * GRID_PITCH_X;
    uint32_t y = 1 + (idx / GRID_COLS) * GRID_PITCH_Y;
    tft_rect(x - 2, y - 1, PRESET_ICON_SMALL_SIZE + 3, GRID_PITCH_Y, color);
}

/**
 * Draw one preset of the overview grid, grey when the input is too low for it.
 * Frames of cells in the same column share a line, so the frame of the
 * selected preset is drawn again last to keep it whole.
 */
static void draw_grid_cell(uint8_t idx)
{
    uint32_t x = GRID_X + (idx % GRID_COLS) * GRID_PITCH_X;
    uint32_t y = 1 + (idx / GRID_COLS) * GRID_PITCH_Y;
    draw_icon(presets[idx].small_icon, PRESET_ICON_SMALL_SIZE, x, y,
              preset_available(idx) ? presets[idx].color : DARKGREY);
    if (idx != cur) {
        draw_grid_frame(idx, BLACK);
    }
    draw_grid_frame(cur, WHITE);
}

/** The line under the overview grid: name and voltage of the selected preset */
static void draw_info(void)
{
    char buf[12];
    uint32_t mv = preset_mv(cur), h = FONT_FULL_SMALL_MAX_GLYPH_HEIGHT;
    info_mv = mv;
    mini_snprintf(buf, sizeof(buf), "%u.%02uV", mv / 1000, (mv % 1000) / 10);
    uint32_t x = draw_text(FONT_FULL_SMALL, presets[cur].name, 2, Y_MESSAGE, h, presets[cur].color, 0);
    uint32_t vx = X_CURRENT - text_width(FONT_FULL_SMALL, buf);
    if (vx > x) {
        tft_fill(x, Y_MESSAGE, vx - x, h, BLACK);
    }
    draw_text(FONT_FULL_SMALL, buf, vx, Y_MESSAGE, h, preset_available(cur) ? WHITE : RED, SCREEN_W);
}

static void draw_message(const char *msg, uint16_t color)
{
    draw_text(FONT_FULL_SMALL, msg, 2, Y_MESSAGE, FONT_FULL_SMALL_MAX_GLYPH_HEIGHT, color, SCREEN_W);
}

/** Show a message for a couple of seconds */
static void flash_message(const char *msg, uint16_t color)
{
    draw_message(msg, color);
    message_until = get_ticks() + MESSAGE_MS;
}

/** The permanent message line, shown when no temporary message is */
static void draw_status_message(void)
{
    if (in_overview()) {
        draw_info();
    } else if (limiting && output_enabled()) {
        draw_message("CURRENT LIMITED", YELLOW);
    } else if (!preset_available(cur)) {
        char buf[24];
        uint32_t need = (preset_mv(cur) * 11 + 9) / 10; /** V_in must be V_out * VIN_VOUT_RATIO */
        mini_snprintf(buf, sizeof(buf), "NEED %u.%uV INPUT", need / 1000, (need % 1000) / 100);
        draw_message(buf, RED);
    } else {
        draw_message("", BLACK);
    }
}

/** Load the selected preset's settings into the number items */
static void show_settings(void)
{
    presets_voltage.value = preset_mv(cur);
    presets_voltage.color = preset_available(cur) ? presets[cur].color : RED;
    presets_current.value = ilimit[cur];
    presets_current.color = LIGHTGREY; /** A limit, white when it shows the measured current */
    presets_voltage.ui.needs_redraw = true;
    presets_current.ui.needs_redraw = true;
}

/** Redraw the overview grid, or the selected preset's screen */
static void redraw_all(void)
{
    message_until = 0;
    if (in_overview()) {
        tft_fill(0, 0, SCREEN_W, Y_MESSAGE, BLACK);
        for (uint8_t i = 0; i < NUM_PRESETS; i++) {
            draw_grid_cell(i);
        }
        draw_info();
        return;
    }
    uint32_t x = (SCREEN_W - text_width(FONT_LABEL, presets[cur].name)) / 2;
    tft_fill(0, 0, SCREEN_W, Y_MESSAGE, BLACK);
    draw_icon(presets[cur].icon, PRESET_ICON_SIZE, X_ICON, Y_ICON, presets[cur].color);
    tft_fill(0, Y_NAME, x, FONT_LABEL_MAX_GLYPH_HEIGHT, BLACK);
    draw_text(FONT_LABEL, presets[cur].name, x, Y_NAME, FONT_LABEL_MAX_GLYPH_HEIGHT, presets[cur].color, SCREEN_W);
    draw_bar();
    if (!output_enabled()) {
        show_settings();
    }
    draw_status_message();
    presets_voltage.ui.draw(&presets_voltage.ui);
    presets_current.ui.draw(&presets_current.ui);
    presets_voltage.ui.needs_redraw = false;
    presets_current.ui.needs_redraw = false;
}

/** Write a past unit only when its value changed, sparing the flash */
static void past_store(past_t *past, uint32_t id, int32_t value)
{
    uint32_t length;
    int32_t *p = 0;
    if (past_read_unit(past, id, (const void**) &p, &length) && p && length == 4 && *p == value) {
        return;
    }
    /** @todo: past bug causes corruption for units smaller than 4 bytes (#27) */
    if (!past_write_unit(past, id, (void*) &value, 4)) {
        dbg_printf("Error: past write failed\n");
    }
}

static past_t *g_past;

static void save_settings(void)
{
    if (g_past) {
        past_save(g_past);
    }
}

/** Switch the output off as if ON/OFF had been pressed */
static void output_off(void)
{
    if (output_enabled()) {
        presets_screen.is_enabled = false;
        presets_enable(false);
        opendps_update_power_status(false);
    }
}

/**
 * Give the encoder to one number item, or to none. Settings are saved to flash
 * when an item loses it, and only the values that changed are written. This
 * never redraws the whole screen: a full redraw takes tens of milliseconds on
 * the DPS, and one button press must do at most one before the main loop
 * kicks the watchdog.
 */
static void set_focus(ui_number_t *item)
{
    ui_number_t *old = focused_item();
    if (old == item) {
        return;
    }
    if (old) {
        MCALL(old, lost_focus);
        old->ui.needs_redraw = true;
        save_settings();
    }
    if (item) {
        presets_screen.cur_item = item == &presets_voltage ? 0 : 1;
        MCALL(item, got_focus);
        item->value = item == &presets_voltage ? (int32_t) preset_mv(cur) : ilimit[cur];
        item->ui.needs_redraw = true;
    }
}

/** Start editing the open preset: the Custom voltage, or the current limit */
static void start_editing(void)
{
    presets_voltage.cur_digit = 2;
    presets_current.cur_digit = 1;
    set_focus(cur == PRESET_CUSTOM ? &presets_voltage : &presets_current);
}

/** Show the selected preset in full screen, ready to edit */
static void open_preset(void)
{
    opened = true;
    start_editing();
    redraw_all();
}

/** Go back to the grid, saving what was edited */
static void close_preset(void)
{
    set_focus(NULL);
    opened = false;
    redraw_all();
}

static void select_preset(uint8_t idx)
{
    if (idx >= NUM_PRESETS) {
        return;
    }
    uint8_t old = cur;
    output_off();
    set_focus(NULL);
    cur = idx;
    presets_voltage.max = vmax;
    if (opened) {
        start_editing();
        redraw_all();
    } else {
        draw_grid_cell(old);
        draw_grid_cell(cur);
        message_until = 0;
        draw_info();
    }
}

/****************************************************************************
 * Screen callbacks
 */

static bool presets_handle_event(event_t event)
{
    switch (event) {
        case event_rot_left:
        case event_rot_right:
            if (output_enabled()) {
                flash_message("TURN OFF TO CHANGE", YELLOW);
            } else if (opened) {
                return false;
            } else if (event == event_rot_left && cur > 0) {
                select_preset(cur - 1);
            } else if (event == event_rot_right && cur < PRESET_CUSTOM) {
                select_preset(cur + 1);
            }
            return true;

        case event_rot_press: {
            ui_number_t *f = focused_item();
            if (f == NULL) {
                return true;
            }
            if (cur == PRESET_CUSTOM && f->cur_digit == 0) {
                ui_number_t *next = f == &presets_voltage ? &presets_current : &presets_voltage;
                next->cur_digit = next->num_digits + next->num_decimals - 1;
                set_focus(next);
                return true;
            }
            return false;
        }

        case event_button_m1:
            select_preset(PRESET_M1);
            return true;

        case event_button_m2:
            select_preset(PRESET_M2);
            return true;

        case event_button_sel:
            if (output_enabled()) {
                flash_message("TURN OFF FIRST", YELLOW);
            } else if (opened) {
                close_preset();
            } else {
                open_preset();
            }
            return true;

        case event_button_enable:
            if (!output_enabled()) {
                if (!opened) {
                    flash_message("PRESS SET FIRST", YELLOW);
                    return true;
                }
                if (!preset_available(cur)) {
                    flash_message("INPUT TOO LOW", RED);
                    return true;
                }
                set_focus(NULL);
            }
            return false; /** uui toggles the output, then calls presets_enable() */

        /** event_rot_left_set / event_rot_right_set fall through to uui: they
         *  switch to the other function screens when any are built in, and
         *  uui switches this screen's output off first */
        default:
            return false;
    }
}

static void presets_enable(bool enable)
{
    if (enable) {
        set_focus(NULL);
        out_mv = preset_target_mv(cur);
        (void) pwrctl_set_vout(out_mv);
        (void) pwrctl_set_iout(ilimit[cur]);  /** Constant current limit, in hardware */
        (void) pwrctl_set_ilimit(0xFFFF);     /** Prevent OCP from switching the output off */
        (void) pwrctl_set_vlimit(0xFFFF);     /** Prevent OVP from firing */
        pwrctl_enable_vout(true);
    } else {
        pwrctl_enable_vout(false);
    }
    limiting = false;
    show_settings();
    if (enable) {
        presets_current.color = WHITE;
    } else if (opened) {
        start_editing();
    }
    if (opened) {
        message_until = 0;
        draw_bar();
        draw_status_message();
    } else if (enable) {
        opened = true;
        redraw_all();
    }
}

static void voltage_changed(ui_number_t *item)
{
    /** Only the Custom preset ever gives focus to the voltage */
    if (cur == PRESET_CUSTOM) {
        custom_mv = item->value;
        if (output_enabled()) {
            out_mv = custom_mv;
            (void) pwrctl_set_vout(out_mv);
        }
        presets_voltage.color = preset_available(cur) ? presets[cur].color : RED;
        draw_status_message();
    }
}

static void current_changed(ui_number_t *item)
{
    ilimit[cur] = item->value;
    if (output_enabled()) {
        (void) pwrctl_set_iout(ilimit[cur]);
    }
}

static void presets_activated(void)
{
    redraw_all();
}

static void update_measurement(ui_number_t *item, int32_t setting, int32_t measured)
{
    /** Round to the 10 mV / 10 mA shown, the number item would truncate */
    int32_t value = item->ui.has_focus ? setting : (measured + 5) / 10 * 10;
    if (item->value != value) {
        item->value = value;
        item->ui.draw(&item->ui);
    }
}

static void presets_tick(void)
{
    uint16_t i_out_raw, v_in_raw, v_out_raw;
    hw_get_adc_values(&i_out_raw, &v_in_raw, &v_out_raw);

    vmax = (float) pwrctl_calc_vin(v_in_raw) / VIN_VOUT_RATIO + 0.5f;
    presets_voltage.max = vmax;
    uint32_t available = available_mask();
    if (available != was_available) {
        uint32_t changed = available ^ was_available;
        was_available = available;
        if (in_overview()) {
            for (uint8_t i = 0; i < NUM_PRESETS; i++) {
                if (changed & (1u << i)) {
                    draw_grid_cell(i);
                }
            }
        } else if (!output_enabled()) {
            show_settings();
            presets_voltage.ui.draw(&presets_voltage.ui);
        }
        if (!message_until) {
            draw_status_message();
        }
    } else if (in_overview() && !message_until && preset_mv(cur) != info_mv) {
        draw_info();
    }

    if (message_until && get_ticks() > message_until) {
        message_until = 0;
        draw_status_message();
    }

    if (output_enabled()) {
        int32_t v = pwrctl_calc_vout(v_out_raw), i = pwrctl_calc_iout(i_out_raw);
        bool now_limiting = i + LIMIT_MARGIN_MA >= ilimit[cur] && v + LIMIT_SAG_MV < (int32_t) preset_mv(cur);
        if (now_limiting != limiting) {
            limiting = now_limiting;
            presets_current.color = limiting ? YELLOW : WHITE;
            presets_current.ui.draw(&presets_current.ui);
            if (!message_until) {
                draw_status_message();
            }
        }
        update_measurement(&presets_voltage, preset_mv(cur), v);
        update_measurement(&presets_current, ilimit[cur], i);
    }
}

static void past_save(past_t *past)
{
    past_store(past, PAST_CUSTOM_MV, custom_mv);
    for (uint32_t i = 0; i < NUM_PRESETS; i++) {
        past_store(past, PAST_ILIMIT(i), ilimit[i]);
    }
}

static void past_restore(past_t *past)
{
    uint32_t length;
    int32_t *p = 0;
    g_past = past;
    for (uint32_t i = 0; i < NUM_PRESETS; i++) {
        ilimit[i] = presets[i].ma;
        if (past_read_unit(past, PAST_ILIMIT(i), (const void**) &p, &length) && p
            && *p >= 0 && *p <= CONFIG_DPS_MAX_CURRENT) {
            ilimit[i] = *p;
        }
    }
    if (past_read_unit(past, PAST_CUSTOM_MV, (const void**) &p, &length) && p && *p >= 0) {
        custom_mv = *p;
    }
}

/****************************************************************************
 * Remote control (dpsctl): preset=<index>, current=<mA>, voltage=<mV> (Custom only)
 */

static set_param_status_t set_parameter(char *name, char *value)
{
    int32_t ivalue = atoi(value);
    if (strcmp("preset", name) == 0) {
        if (ivalue < 0 || ivalue >= (int32_t) NUM_PRESETS) {
            return ps_range_error;
        }
        select_preset(ivalue);
        save_settings();
        return ps_ok;
    } else if (strcmp("current", name) == 0 || strcmp("i", name) == 0) {
        if (ivalue < presets_current.min || ivalue > presets_current.max) {
            return ps_range_error;
        }
        presets_current.value = ivalue;
        current_changed(&presets_current);
        if (!output_enabled()) {
            show_settings();
        }
        save_settings();
        return ps_ok;
    } else if (strcmp("voltage", name) == 0 || strcmp("u", name) == 0) {
        if (cur != PRESET_CUSTOM) {
            return ps_not_supported; /** Fixed presets have fixed voltages */
        }
        if (ivalue < 0 || (uint32_t) ivalue > vmax) {
            return ps_range_error;
        }
        presets_voltage.value = ivalue;
        voltage_changed(&presets_voltage);
        if (!output_enabled()) {
            show_settings();
        }
        save_settings();
        return ps_ok;
    }
    return ps_unknown_name;
}

static set_param_status_t get_parameter(char *name, char *value, uint32_t value_len)
{
    if (strcmp("preset", name) == 0) {
        (void) mini_snprintf(value, value_len, "%d", cur);
        return ps_ok;
    } else if (strcmp("voltage", name) == 0 || strcmp("u", name) == 0) {
        (void) mini_snprintf(value, value_len, "%d", preset_mv(cur));
        return ps_ok;
    } else if (strcmp("current", name) == 0 || strcmp("i", name) == 0) {
        (void) mini_snprintf(value, value_len, "%d", ilimit[cur]);
        return ps_ok;
    }
    return ps_unknown_name;
}

void func_presets_init(uui_t *ui)
{
    uint16_t i_out_raw, v_in_raw, v_out_raw;
    hw_get_adc_values(&i_out_raw, &v_in_raw, &v_out_raw);
    (void) i_out_raw;
    (void) v_out_raw;
    vmax = (float) pwrctl_calc_vin(v_in_raw) / VIN_VOUT_RATIO + 0.5f;
    presets_voltage.max = vmax;
    number_init(&presets_voltage);
    presets_voltage.cur_digit = 2; /** Edit whole volts first */
    number_init(&presets_current);
    number_draw = presets_voltage.ui.draw;
    presets_voltage.ui.draw = &number_item_draw;
    presets_current.ui.draw = &number_item_draw;
    presets_current.cur_digit = 1; /** Edit tenths of amps first */
    uui_add_screen(ui, &presets_screen); /** Calls past_restore */
    was_available = available_mask();
    show_settings();
}
