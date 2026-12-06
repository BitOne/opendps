#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include <unistd.h>

char  _bootcom_start[16];


void scb_reset_system(void)
{
	printf("scb_reset_system!\n");
}

/** Milliseconds since the emulator started, like the SysTick counter */
uint64_t get_ticks(void)
{
	static uint64_t start;
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	uint64_t now = (uint64_t) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
	if (!start)
		start = now - 1;
	return now - start;
}

void delay_ms(uint32_t t)
{
	usleep(t * 1000);
}

void usart_send_blocking(uint32_t usart, char ch)
{
	printf("TX 0x%02x ('%c')\n", ch, ch);
}

void usart_wait_send_ready(uint32_t usart)
{
	(void) usart;
}
