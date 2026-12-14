# OpenDPS emulator: runs the firmware UI and power control logic on a PC,
# with an emulated display (framebuffer) and power stage.
#   make                  build ./dpsemu (DPS3005, CV and CC functions)
#   make test             run the automated emulator tests
#   make FW_DIR=<dir>     build from another firmware tree, e.g. a stock one
TARGET = dpsemu
MODEL ?= DPS3005
LIBS = -lm -lpthread
CC = gcc
FW_DIR ?= ../opendps
FUNC_FLAGS ?= -DCONFIG_CV_ENABLE -DCONFIG_CC_ENABLE
EXTRA_SRCS ?= func_cv.c func_cc.c
CFLAGS = -m32 -g -O0 -Wall -I. -I$(FW_DIR) -D$(MODEL) -DDPS_EMULATOR -DCONFIG_SERIAL_PROTOCOL \
         -Ddbg_printf=printf -DCOLOR_INPUT=WHITE -DCOLOR_VOLTAGE=WHITE -DCOLOR_AMPERAGE=WHITE \
         -DCONFIG_DEFAULT_VOUT=5000 -DCONFIG_DEFAULT_ILIMIT=500 -DCONFIG_POWER_COLORED \
         -DGIT_VERSION=\"emu\" -DCOLORSPACE=0 -Wno-missing-braces $(FUNC_FLAGS)

vpath %.c $(FW_DIR)

# Emulator specific sources
SRCS = dpsemul.c flash.c hw.c dac.c misc.c emu_display.c
# Firmware sources, shared with the real build
SRCS += opendps.c event.c past.c ringbuf.c pwrctl.c uui.c uui_number.c tft.c \
        bootcom.c crc16.c uframe.c protocol.c protocol_handler.c settings_calibration.c \
        gfx_lookup.c font-full_small.c font-meter_small.c font-meter_medium.c font-meter_large.c \
        gfx-cc.c gfx-crosshair.c gfx-cv.c gfx-cl.c gfx-padlock.c gfx-thermometer.c gfx-wifi.c \
        gfx-ethernet.c gfx-poweron.c gfx-poweroff.c mini-printf.c
SRCS += $(EXTRA_SRCS)

OBJDIR ?= obj
OBJECTS = $(addprefix $(OBJDIR)/, $(SRCS:.c=.o))

.PHONY: default all clean test
default: $(TARGET)
all: default

$(OBJDIR)/%.o: %.c $(wildcard *.h) $(wildcard $(FW_DIR)/*.h) Makefile
	@mkdir -p $(OBJDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJECTS)
	$(CC) $(CFLAGS) $(OBJECTS) $(LIBS) -o $@

test: $(TARGET)
	python3 tests/test_stock.py ./$(TARGET)
	./smoke_test.sh

clean:
	rm -rf obj *.o $(TARGET) dpsemu.log
