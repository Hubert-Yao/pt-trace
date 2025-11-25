# Makefile for pt_tracer

CC = gcc
CFLAGS = -Wall -Wextra -O2 -I../include
LDFLAGS =

TARGET = pt_tracer
SRC = pt_tracer.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)
	@echo "Built $(TARGET) successfully"

clean:
	rm -f $(TARGET)
	rm -f pt_trace_*.dat
	@echo "Cleaned"
