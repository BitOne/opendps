/* 
 * The MIT License (MIT)
 * 
 * Copyright (c) 2018 Johan Kanflo (github.com/kanflo)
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

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <semaphore.h>
#include <time.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include "dpsemul.h"
#include "flash.h"
#include "event.h"
#include "tft.h"
#include "dbg_printf.h"
#include "uframe.h"
#include "dac.h"
#include "emu_hw.h"
#include "pwrctl.h"

#define UDP_RX_BUF_LEN       (512)
#define DPS_PORT            (5005)

/** Handles to the UDP comms thread and the stdin thread (interactive mode) */
pthread_t udp_th, stdin_th;

/** UDP socket handle */
int comm_sock;

/** Current connected client, one at a time please */
struct sockaddr_in comm_client_sock;

/**
 * @brief      Send a frame on the emulator 'USART' which is the UDP port.
 *             Called from protocol_handler.c
 *
 * @param      frame   The frame
 * @param[in]  length  The length
 */
void dps_emul_send_frame(frame_t *frame)
{
    int slen = sizeof(comm_client_sock);

    printf("[Com] Transmitted %u bytes\n", frame->length);
    for (uint32_t i = 0; i < frame->length; ++i)
         printf(" 0x%02X\n", frame->buffer[i]);

    if (sendto(comm_sock, frame->buffer, frame->length, 0, (struct sockaddr*) &comm_client_sock, slen) == -1) {
        printf("Error: sendto()\n");
    }
}

/**
 * @brief      This is the UDP communications thread
 *
 * @param[in]  arg   thread arguments
 */
void* comm_thread(void *arg)
{
    printf("Comms thread listening on UDP port %d\n", DPS_PORT);
    struct sockaddr_in si_me;
    size_t recv_len;
    char buf[UDP_RX_BUF_LEN];
    socklen_t slen = sizeof(comm_client_sock);
    
    if ((comm_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)) == -1) {
        printf("Error: socket\n");
        exit(EXIT_FAILURE);
    }
    
    memset((char *) &si_me, 0, sizeof(si_me));
    si_me.sin_family = AF_INET;
    si_me.sin_port = htons(DPS_PORT);
    si_me.sin_addr.s_addr = htonl(INADDR_ANY);
    
    if(bind(comm_sock, (struct sockaddr*)&si_me, sizeof(si_me) ) == -1) {
        printf("Error: could not bind to port %d\n", DPS_PORT);
    }
    
    while(1) {
        if ((recv_len = recvfrom(comm_sock, buf, UDP_RX_BUF_LEN, 0, (struct sockaddr *) &comm_client_sock, &slen)) == -1) {
            printf("Error: recvfrom()\n");
        }
        printf("[Com] Received %u bytes\n", (unsigned) recv_len);
        for (int i = 0; i < recv_len; i++) {
            if (!event_put(event_uart_rx, buf[i])) {
                dbg_printf("Error: event queue overflowed\n");
            }
        }
    }
    
    //close(sock);
    return NULL;
}

/** Number of virtual milliseconds left to run for the current 'wait' command */
static uint32_t wait_left;
static bool script_mode = true;

static event_t button_event(const char *name)
{
    static const struct { const char *name; event_t event; } map[] = {
        { "m1", event_button_m1 }, { "m2", event_button_m2 },
        { "m1m2", event_buttom_m1_and_m2 }, { "sel", event_button_sel },
        { "on", event_button_enable }, { "press", event_rot_press },
        { "left", event_rot_left }, { "right", event_rot_right },
        { "leftset", event_rot_left_set }, { "rightset", event_rot_right_set },
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (strcmp(map[i].name, name) == 0)
            return map[i].event;
    return event_none;
}

static void print_state(void)
{
    uint32_t v, i, ilim;
    bool cc;
    emu_get_output(&v, &i, &ilim, &cc);
    printf("STATE out=%d vout_mv=%u iout_ma=%u ilimit_ma=%u cc=%d ocp_ma=%u vin_mv=%u dac_v=%u dac_i=%u t=%llu\n",
           emu_output_enabled(), v, i, ilim, cc, (unsigned) pwrctl_get_ilimit(), emu_vin_mv,
           (unsigned) emu_dac_dhr12r1, (unsigned) emu_dac_dhr12r2,
           (unsigned long long) emu_ticks_ms);
}

/** Run one command line, see emu_poll() */
static void run_command(const char *line)
{
    char cmd[32] = "", arg[200] = "";
    if (sscanf(line, "%31s %199s", cmd, arg) < 1 || cmd[0] == '#')
        return;
    event_t ev = button_event(cmd);
    if (ev != event_none) {
        event_put(ev, strcmp(arg, "long") == 0 ? press_long : press_short);
        printf("OK\n");
    } else if (strcmp(cmd, "wait") == 0) {
        /** Interactive mode runs in real time: nothing to wait for */
        wait_left = script_mode ? (uint32_t) atoi(arg) : 0;
        if (!wait_left)
            printf("OK\n");
    } else if (strcmp(cmd, "vin") == 0) {
        emu_vin_mv = (uint32_t) atoi(arg);
        printf("OK\n");
    } else if (strcmp(cmd, "load") == 0) {
        emu_load_mohm = (uint32_t) (atof(arg) * 1000.0 + 0.5);
        printf("OK\n");
    } else if (strcmp(cmd, "state") == 0) {
        print_state();
        printf("OK\n");
    } else if (strcmp(cmd, "shot") == 0) {
        printf(emu_display_save_ppm(arg) ? "OK\n" : "ERR cannot write %s\n", arg);
    } else if (strcmp(cmd, "quit") == 0) {
        printf("OK\n");
        fflush(stdout);
        exit(EXIT_SUCCESS);
    } else {
        printf("ERR unknown command %s\n", cmd);
    }
    fflush(stdout);
}

/** Interactive mode: stdin is read by a thread, one line at a time */
static pthread_mutex_t pending_lock = PTHREAD_MUTEX_INITIALIZER;
static char pending_line[256];
static volatile bool line_pending;

static void* stdin_thread(void *arg)
{
    char line[256];
    (void) arg;
    while (fgets(line, sizeof(line), stdin)) {
        pthread_mutex_lock(&pending_lock);
        strcpy(pending_line, line);
        line_pending = true;
        pthread_mutex_unlock(&pending_lock);
        while (line_pending)
            usleep(1000);
    }
    return NULL;
}

static uint64_t real_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/**
 * @brief      Command interface, one command per line on stdin, each
 *             acknowledged with OK or ERR on stdout. Called from the firmware
 *             main loop only when its event queue is empty, so every command
 *             runs after the previous one has been fully handled.
 *
 *             In script mode (default) time is virtual and only advances
 *             with 'wait', making runs deterministic. In interactive mode
 *             (-u) time follows the real clock and dpsctl can connect.
 *
 *             m1 | m2 | m1m2 | sel | on | press | left | right [long]
 *             leftset | rightset  (encoder turned while pressed)
 *             wait <ms>          advance virtual time, running the UI ticks
 *             vin <mV>           set the input supply voltage
 *             load <ohm>         resistive load on the output, 0 = open
 *             state              print the emulated power stage state
 *             shot <file.ppm>    save the display content
 *             quit
 */
void emu_poll(void)
{
    char line[256];
    if (!script_mode) {
        static uint64_t start;
        if (!start)
            start = real_ms() - 1;
        emu_ticks_ms = real_ms() - start;
        if (line_pending) {
            pthread_mutex_lock(&pending_lock);
            strcpy(line, pending_line);
            line_pending = false;
            pthread_mutex_unlock(&pending_lock);
            run_command(line);
        } else {
            usleep(200); /** Spare the CPU */
        }
        return;
    }
    if (wait_left) {
        wait_left--;
        emu_ticks_ms++;
        if (!wait_left)
            printf("OK\n");
        return;
    }
    fflush(stdout);
    if (!fgets(line, sizeof(line), stdin))
        exit(EXIT_SUCCESS);
    run_command(line);
}

/**
 * @brief      Emulator init
 *
 * @param[in]  past       pointer to the past
 * @param[in]  argc argv  program argument
 */
void dps_emul_init(past_t *past, int argc, char const *argv[])
{

    size_t optind;
    char *file_name = 0;
    bool write_past = false;
    for (optind = 1; optind < argc; optind++) {
        switch (argv[optind][1]) {
	        case 'p':
	        	file_name = (char*) argv[optind+1];
	        	optind++;
	        	break;
	        case 'w':
			    write_past = true;
	        	break;
	        case 'u':
	            script_mode = false;
	            break;
	        default:
	            fprintf(stderr, "Usage: %s [-p past.bin] [-w] [-u]\n", argv[0]);
	            exit(EXIT_FAILURE);
        }   
    }   

	if (!script_mode) {
	    printf("OpenDPS Emulator, UDP comms on port %d\n", DPS_PORT);
	    pthread_create(&udp_th, NULL, comm_thread, "UDP comms thread");
	    pthread_create(&stdin_th, NULL, stdin_thread, "stdin thread");
	}
	flash_emul_init(past, file_name, write_past);
}
