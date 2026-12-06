#ifndef __EMU_GPIO_H__
#define __EMU_GPIO_H__
#include <stdint.h>
/** Emulated GPIO: ports and pins are tracked so the emulator can tell
 *  whether the power stage output is switched on (PB11 low on DPS5005/3005). */
#define GPIOA 0
#define GPIOB 1
#define GPIOC 2
#define GPIO0  (1u << 0)
#define GPIO1  (1u << 1)
#define GPIO2  (1u << 2)
#define GPIO3  (1u << 3)
#define GPIO4  (1u << 4)
#define GPIO5  (1u << 5)
#define GPIO6  (1u << 6)
#define GPIO7  (1u << 7)
#define GPIO8  (1u << 8)
#define GPIO9  (1u << 9)
#define GPIO10 (1u << 10)
#define GPIO11 (1u << 11)
#define GPIO12 (1u << 12)
#define GPIO13 (1u << 13)
#define GPIO14 (1u << 14)
#define GPIO15 (1u << 15)
extern volatile uint16_t emu_gpio_odr[3];
#define gpio_set(port, pin)   (emu_gpio_odr[(port)] |= (uint16_t)(pin))
#define gpio_clear(port, pin) (emu_gpio_odr[(port)] &= (uint16_t)~(pin))
#endif
