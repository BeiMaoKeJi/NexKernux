CC      ?= gcc
CFLAGS  ?= -O2 -g -Wall -Wextra -std=c11 -Iinclude
LDFLAGS ?=
LDLIBS  ?= -lz

SRC = src/image.c src/kallsyms.c src/arm64.c src/patch.c src/hook.c src/syscall.c src/agent.c src/boot.c
OBJ = $(SRC:.c=.o)

BIN = build/nexkernux

all: $(BIN)

$(BIN): $(OBJ) src/main.o
	@mkdir -p build
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

tests/mkfixture: tests/mkfixture.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

test: $(BIN) tests/mkfixture
	./tests/run_tests.sh

clean:
	rm -f $(OBJ) src/main.o $(BIN) tests/mkfixture

.PHONY: all test clean
