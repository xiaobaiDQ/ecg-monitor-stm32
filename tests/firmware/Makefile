# 主机端固件单测（MinGW-w64 gcc）。
# 用法：mingw32-make -C tests/firmware run
CC      ?= E:/DevTools/mingw64/bin/gcc.exe
CFLAGS  ?= -std=c99 -Wall -Wextra -Werror -O2
ROOT    := ../..
SERVICES := $(wildcard $(ROOT)/firmware/services/*.c)
TESTS    := $(wildcard *.c)
INCLUDES := -I$(ROOT)/firmware/services -I$(ROOT)/firmware/config

.PHONY: all run clean

all: run

build/firmware_tests.exe: $(TESTS) $(SERVICES)
	@mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $(TESTS) $(SERVICES)

run: build/firmware_tests.exe
	./build/firmware_tests.exe

clean:
	rm -rf build