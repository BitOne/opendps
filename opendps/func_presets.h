/*
 * The MIT License (MIT)
 *
 * Presets screen for OpenDPS: pick a fixed output voltage from a list instead
 * of dialing it in. See func_presets.c for the behaviour.
 */

#ifndef __FUNC_PRESETS_H__
#define __FUNC_PRESETS_H__

#include "uui.h"

/**
 * @brief      Initialise the presets module and add its screen to the UI
 *
 * @param      ui    The user interface
 */
void func_presets_init(uui_t *ui);

#endif // __FUNC_PRESETS_H__
