CC      = gcc
CFLAGS  = -std=c99 -Wall -Wextra -Werror -g
SRCS    = $(wildcard src/*.c)
HDRS    = $(wildcard src/*.h)
OBJS    = $(SRCS:src/%.c=build/%.o)
TARGET  = shell.out

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

build/%.o: src/%.c $(HDRS) | build
	$(CC) $(CFLAGS) -c $< -o $@

build:
	mkdir -p build

clean:
	rm -rf build $(TARGET)

test: $(TARGET)
	python3 tests/test_shell.py ./$(TARGET)
