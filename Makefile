CC      := gcc
STD     := -std=c11 -D_GNU_SOURCE
WARN    := -Wall -Wextra -Werror
CFLAGS  := $(STD) -O2 $(WARN) -Iinclude
DBGFLAGS:= $(STD) -g -O1 $(WARN) -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude

TARGET  := bin/os-shell
SRCS    := src/main.c src/parser.c src/executor.c src/builtins.c \
           src/jobs.c src/profiler.c src/proc_tree.c src/terminal.c
OBJS    := $(patsubst src/%.c,build/%.o,$(SRCS))
DBGS    := $(patsubst src/%.c,build/%.dbg.o,$(SRCS))

.PHONY: all debug test bench clean

all: $(TARGET)

$(TARGET): $(OBJS) | bin
	$(CC) $(CFLAGS) -o $@ $(OBJS)

build/%.o: src/%.c include/shell.h | build
	$(CC) $(CFLAGS) -c $< -o $@

debug: $(DBGS) | bin
	$(CC) $(DBGFLAGS) -o $(TARGET) $(DBGS)

build/%.dbg.o: src/%.c include/shell.h | build
	$(CC) $(DBGFLAGS) -c $< -o $@

bin:
	mkdir -p bin

build:
	mkdir -p build

test: $(TARGET)
	bash tests/run_tests.sh

bench: $(TARGET)
	bash benchmarks/bench.sh
	@if python3 -c "import matplotlib" 2>/dev/null; then \
		python3 benchmarks/plot_metrics.py; \
	elif command -v python.exe >/dev/null 2>&1 && python.exe -c "import matplotlib" 2>/dev/null; then \
		python.exe benchmarks/plot_metrics.py; \
	else \
		echo "Warning: matplotlib not found; skipping PNG chart generation."; \
	fi

clean:
	rm -rf build bin
