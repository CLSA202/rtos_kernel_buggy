# Makefile — RTOS Kernel
CC      = gcc
CFLAGS  = -Wall -Wextra -std=c11 -I include -g
SRC     = src/scheduler.c src/semaphore.c src/queue.c
TEST_SRC= tests/test_harness.c

TARGET  = rtos_test

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(SRC) $(TEST_SRC)
	$(CC) $(CFLAGS) $(SRC) $(TEST_SRC) -o $(TARGET)

test: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET)
