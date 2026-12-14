/*
 * Emulator stubs for MCU services. Time is virtual: in script mode it only
 * advances with the 'wait' command, which makes test runs deterministic; in
 * interactive mode (-u) emu_poll() keeps it in step with the real clock.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

char _bootcom_start[16];
volatile uint64_t emu_ticks_ms = 1;

void scb_reset_system(void) { printf("scb_reset_system!\n"); }
uint64_t get_ticks(void) { return emu_ticks_ms; }
void delay_ms(uint32_t t) { emu_ticks_ms += t; }
void usart_send_blocking(uint32_t usart, char ch) { (void) usart; (void) ch; }
void usart_wait_send_ready(uint32_t usart) { (void) usart; }
