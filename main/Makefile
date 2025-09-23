# Simple example Makefile for using libtcp.a
# This demonstrates how to build a program that uses the libtcp static library

CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -pthread
INCLUDES = -I../include

# Paths to the library
LIB_DIR = ../build/debug
LIB_NAME = libtcp.a
STATIC_LIB = $(LIB_DIR)/$(LIB_NAME)

# Output executable
TARGET = echo_server

# Source files
SOURCES = main.c

# Object files
OBJECTS = $(SOURCES:.c=.o)

# Default target
all: $(TARGET)

# Build the executable by linking with the static library
$(TARGET): $(OBJECTS) $(STATIC_LIB)
	$(CC) $(OBJECTS) $(STATIC_LIB) -lpthread -o $(TARGET)

# Compile source files
%.o: %.c
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

# Build the library first (if it doesn't exist)
$(STATIC_LIB):
	@echo "Building libtcp library..."
	cd .. && make MODE=debug

# Clean up build artifacts
clean:
	rm -f $(OBJECTS) $(TARGET)

# Clean everything including the library
clean-all: clean
	cd .. && make clean

# Run the example
run: $(TARGET)
	./$(TARGET)

# Test with telnet (run in another terminal)
test:
	@echo "Run this in another terminal:"
	@echo "telnet 127.0.0.1 8080"

.PHONY: all clean clean-all run test

# Usage examples:
# make           - Build the example
# make run       - Build and run the echo server
# make clean     - Clean object files and executable
# make clean-all - Clean everything including library
# make test      - Show how to test the server