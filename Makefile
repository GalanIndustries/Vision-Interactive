AVR_PREFIX ?= avr-
AVR_CC = $(AVR_PREFIX)gcc
AVR_SIZE = $(AVR_PREFIX)size
AVR_OBJCOPY = $(AVR_PREFIX)objcopy
WARNINGS = -Wall -Wextra -Werror
INCLUDES = -Ikernel -Ihal -Igraphics -Iapplications
AVR_FLAGS = -mmcu=atmega328p -DF_CPU=16000000UL -std=c11 -Os \
            -ffunction-sections -fdata-sections -fstack-usage $(WARNINGS) $(INCLUDES)
SOURCES = firmware/main.c kernel/scheduler.c hal/avr/uno.c graphics/protocol.c graphics/draw.c applications/desktop.c applications/calc.c applications/pong.c applications/sport.c
OBJECTS = $(SOURCES:%.c=build/avr/%.o)

.PHONY: all size test clean
all: build/lineos.hex size

build/avr/%.o: %.c
	mkdir -p $(dir $@)
	$(AVR_CC) $(AVR_FLAGS) -MMD -MP -c $< -o $@

-include $(OBJECTS:.o=.d)

build/lineos.elf: $(OBJECTS)
	$(AVR_CC) -mmcu=atmega328p -Wl,--gc-sections,-Map,build/lineos.map $^ -o $@

build/lineos.hex: build/lineos.elf
	$(AVR_OBJCOPY) -O ihex -R .eeprom $< $@

size: build/lineos.elf
	$(AVR_SIZE) -C --mcu=atmega328p $<

test: build/test_scheduler
	./build/test_scheduler

build/test_scheduler: tests/test_scheduler.c kernel/scheduler.c kernel/scheduler.h
	mkdir -p build
	$(CC) -std=c11 -O2 $(WARNINGS) $(INCLUDES) $(filter %.c,$^) -o $@

clean:
	rm -rf build

WIN_PREFIX ?= x86_64-w64-mingw32-
WIN_CC = $(WIN_PREFIX)clang
WIN_CXX = $(WIN_PREFIX)clang++
WIN_RC = $(WIN_PREFIX)windres
MAKENSIS ?= makensis

.PHONY: windows
windows: build/VisionInteractiveGI.exe

build/windows/protocol.o: graphics/protocol.c graphics/protocol.h
	mkdir -p build/windows
	$(WIN_CC) -std=c11 -O2 $(WARNINGS) -Igraphics -c $< -o $@

build/windows/vision-res.o: host/windows/vision.rc host/windows/vision.ico
	mkdir -p build/windows
	$(WIN_RC) -O coff -i $< -o $@

build/VisionInteractiveGI.exe: build/windows/vision-res.o host/windows/viewer.cpp host/windows/firmware_inspector.cpp host/windows/firmware_disassembly.cpp host/windows/upload.cpp host/windows/upload.h host/windows/ports.h host/windows/firmware_inspector.h host/windows/firmware_disassembly.h build/windows/protocol.o graphics/protocol.h
	$(WIN_CXX) -std=c++17 -O2 $(WARNINGS) -DUNICODE -D_UNICODE -Igraphics \
		-mwindows -municode -static $(filter-out %.h,$^) -o $@ -ld2d1 -ldwrite -ld3d11 -ldxgi -lsetupapi -ladvapi32 -lshell32 -lcomdlg32 -lole32 -lgdi32

.PHONY: test-avr
test-avr: build/lineos.elf build/test_desktop_avr
	./build/test_desktop_avr build/lineos.elf
	./build/test_desktop_avr build/lineos.elf unknown-mcu

SIMAVR_CFLAGS ?= -I/usr/include/simavr
SIMAVR_LIBS ?= -lsimavr
build/test_desktop_avr: tests/test_desktop_avr.c graphics/protocol.c graphics/protocol.h
	mkdir -p build
	$(CC) -std=c11 -O2 $(WARNINGS) -Igraphics $(SIMAVR_CFLAGS) $(filter %.c,$^) -o $@ $(SIMAVR_LIBS)

.PHONY: test-inspector
test-inspector: build/test_firmware_inspector build/lineos.elf build/lineos.hex
	./build/test_firmware_inspector build/lineos.elf build/lineos.hex build/inspector-test-input

build/test_firmware_inspector: tests/test_firmware_inspector.cpp host/windows/firmware_inspector.cpp host/windows/firmware_inspector.h
	mkdir -p build
	$(CXX) -std=c++17 -O2 $(WARNINGS) -Ihost/windows $(filter %.cpp,$^) -o $@

.PHONY: test-port-selection
test-port-selection: build/test_port_selection
	./build/test_port_selection

build/test_port_selection: tests/test_port_selection.cpp host/windows/ports.h
	mkdir -p build
	$(CXX) -std=c++17 -O2 $(WARNINGS) -Ihost/windows $< -o $@

.PHONY: test-sport train-sport
test: test-sport

test-sport: build/test_sport
	./build/test_sport

build/test_sport: tests/test_sport.c applications/sport.c applications/pong.c applications/sport.h applications/pong.h applications/sport_weights.h applications/sport_policy.h applications/sport_policy_weights.h
	mkdir -p build
	$(CC) -std=c11 -O2 $(WARNINGS) $(INCLUDES) $(filter %.c,$^) -o $@

build/train_sport: tools/train_sport.c applications/sport.h
	mkdir -p build
	$(CC) -std=c11 -O2 $(WARNINGS) $(INCLUDES) $< -o $@

train-sport: build/train_sport build/train_sport_policy
	./build/train_sport > build/sport_weights.h
	cmp build/sport_weights.h applications/sport_weights.h
	./build/train_sport_policy > build/sport_policy_weights.h
	cmp build/sport_policy_weights.h applications/sport_policy_weights.h

build/train_sport_policy: tools/train_sport_policy.c applications/sport_policy.h applications/sport.h applications/pong.h
	mkdir -p build
	$(CC) -std=c11 -O2 $(WARNINGS) $(INCLUDES) $< -lm -o $@
