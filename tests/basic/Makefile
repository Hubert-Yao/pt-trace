CC = gcc
CFLAGS = -O0 -g -pie -fPIE

all: test_basic

test_basic: test_basic.c
	$(CC) $(CFLAGS) -o test_basic test_basic.c

clean:
	rm -f test_basic

.PHONY: all clean
