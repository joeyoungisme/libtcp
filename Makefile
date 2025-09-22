# libtcp Makefile
# Build system for TCP library and tester

# Compiler and flags
CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -Werror -pthread -fPIC
CFLAGS += -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L

# Directories
SRC_DIR = src
INCLUDE_DIR = include
BUILD_DIR = build
EXAMPLES_DIR = examples

# Include paths
INCLUDES = -I$(INCLUDE_DIR) -I$(SRC_DIR)/internal

# Build mode (debug/release)
MODE ?= debug
ifeq ($(MODE),debug)
    CFLAGS += -g -Og -DDEBUG
    BUILD_SUBDIR = debug
else ifeq ($(MODE),release)
    CFLAGS += -O2 -DNDEBUG
    BUILD_SUBDIR = release
else
    $(error MODE must be debug or release)
endif

# Output directories and files
BUILD_MODE_DIR = $(BUILD_DIR)/$(BUILD_SUBDIR)
STATIC_LIB = $(BUILD_MODE_DIR)/libtcp.a
TESTER = $(BUILD_MODE_DIR)/tester

# Source files
COMMON_SOURCES = $(wildcard $(SRC_DIR)/common/*.c)
SERVER_SOURCES = $(wildcard $(SRC_DIR)/server/*.c)
CLIENT_SOURCES = $(wildcard $(SRC_DIR)/client/*.c)
MAIN_SOURCES = $(SRC_DIR)/libtcp.c

ALL_SOURCES = $(COMMON_SOURCES) $(SERVER_SOURCES) $(CLIENT_SOURCES) $(MAIN_SOURCES)
TESTER_SOURCES = $(EXAMPLES_DIR)/tester.c

# Object files
ALL_OBJECTS = $(ALL_SOURCES:$(SRC_DIR)/%.c=$(BUILD_MODE_DIR)/%.o)
TESTER_OBJECTS = $(TESTER_SOURCES:$(EXAMPLES_DIR)/%.c=$(BUILD_MODE_DIR)/examples/%.o)

# Default target
.PHONY: all
all: $(STATIC_LIB) $(TESTER)

# Static library
$(STATIC_LIB): $(ALL_OBJECTS) | $(BUILD_MODE_DIR)
	@echo "Creating static library: $@"
	ar rcs $@ $(ALL_OBJECTS)

# Tester executable
$(TESTER): $(TESTER_OBJECTS) $(STATIC_LIB) | $(BUILD_MODE_DIR)
	@echo "Linking tester: $@"
	$(CC) $(CFLAGS) -o $@ $(TESTER_OBJECTS) $(STATIC_LIB)

# Compile source files
$(BUILD_MODE_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_MODE_DIR)
	@mkdir -p $(dir $@)
	@echo "Compiling: $<"
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

# Compile tester files
$(BUILD_MODE_DIR)/examples/%.o: $(EXAMPLES_DIR)/%.c | $(BUILD_MODE_DIR)
	@mkdir -p $(dir $@)
	@echo "Compiling: $<"
	$(CC) $(CFLAGS) $(INCLUDES) -c $< -o $@

# Create build directory
$(BUILD_MODE_DIR):
	mkdir -p $(BUILD_MODE_DIR)/common
	mkdir -p $(BUILD_MODE_DIR)/server
	mkdir -p $(BUILD_MODE_DIR)/client
	mkdir -p $(BUILD_MODE_DIR)/examples

# Clean targets
.PHONY: clean clean-debug clean-release clean-all
clean:
	rm -rf $(BUILD_MODE_DIR)

clean-debug:
	rm -rf $(BUILD_DIR)/debug

clean-release:
	rm -rf $(BUILD_DIR)/release

clean-all:
	rm -rf $(BUILD_DIR)

# Install target (optional)
PREFIX ?= /usr/local
INSTALL_INCLUDE_DIR = $(PREFIX)/include
INSTALL_LIB_DIR = $(PREFIX)/lib

.PHONY: install
install: $(STATIC_LIB)
	install -d $(INSTALL_INCLUDE_DIR)
	install -m 644 $(INCLUDE_DIR)/*.h $(INSTALL_INCLUDE_DIR)/
	install -d $(INSTALL_LIB_DIR)
	install -m 644 $(STATIC_LIB) $(INSTALL_LIB_DIR)/

.PHONY: uninstall
uninstall:
	rm -f $(INSTALL_INCLUDE_DIR)/libtcp.h
	rm -f $(INSTALL_INCLUDE_DIR)/libtcp_types.h
	rm -f $(INSTALL_INCLUDE_DIR)/libtcp_errors.h
	rm -f $(INSTALL_INCLUDE_DIR)/libtcp_config.h
	rm -f $(INSTALL_LIB_DIR)/libtcp.a

# Development helpers
.PHONY: debug release
debug:
	$(MAKE) MODE=debug

release:
	$(MAKE) MODE=release

# Run tester
.PHONY: test
test: $(TESTER)
	$(TESTER)

# Static analysis (requires cppcheck)
.PHONY: check
check:
	@if command -v cppcheck >/dev/null 2>&1; then \
		echo "Running static analysis..."; \
		cppcheck --enable=all --std=c11 --platform=unix64 \
		         --suppress=missingIncludeSystem \
		         $(INCLUDES) $(SRC_DIR) $(EXAMPLES_DIR); \
	else \
		echo "cppcheck not found, skipping static analysis"; \
	fi

# Memory check (requires valgrind)
.PHONY: memcheck
memcheck: $(TESTER)
	@if command -v valgrind >/dev/null 2>&1; then \
		echo "Running memory check..."; \
		valgrind --leak-check=full --show-leak-kinds=all \
		         --track-origins=yes --error-exitcode=1 $(TESTER); \
	else \
		echo "valgrind not found, skipping memory check"; \
	fi

# Show configuration
.PHONY: info
info:
	@echo "Build Configuration:"
	@echo "  MODE: $(MODE)"
	@echo "  CC: $(CC)"
	@echo "  CFLAGS: $(CFLAGS)"
	@echo "  BUILD_DIR: $(BUILD_MODE_DIR)"
	@echo "  STATIC_LIB: $(STATIC_LIB)"
	@echo "  TESTER: $(TESTER)"
	@echo ""
	@echo "Source files:"
	@echo "  Common: $(words $(COMMON_SOURCES)) files"
	@echo "  Server: $(words $(SERVER_SOURCES)) files"
	@echo "  Client: $(words $(CLIENT_SOURCES)) files"
	@echo "  Main: $(words $(MAIN_SOURCES)) files"
	@echo "  Tester: $(words $(TESTER_SOURCES)) files"

# Help target
.PHONY: help
help:
	@echo "Available targets:"
	@echo "  all      - Build library and tester (default)"
	@echo "  debug    - Build in debug mode"
	@echo "  release  - Build in release mode"
	@echo "  clean    - Clean current build mode"
	@echo "  clean-all- Clean all build artifacts"
	@echo "  test     - Run tester program"
	@echo "  check    - Run static analysis (requires cppcheck)"
	@echo "  memcheck - Run memory check (requires valgrind)"
	@echo "  install  - Install library and headers"
	@echo "  uninstall- Remove installed files"
	@echo "  info     - Show build configuration"
	@echo "  help     - Show this help"
	@echo ""
	@echo "Build modes:"
	@echo "  MODE=debug   - Debug build with symbols (default)"
	@echo "  MODE=release - Optimized release build"

# Dependency tracking (simple version)
-include $(ALL_OBJECTS:.o=.d)
-include $(TESTER_OBJECTS:.o=.d)

$(BUILD_MODE_DIR)/%.d: $(SRC_DIR)/%.c | $(BUILD_MODE_DIR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MM $< | sed 's|^.*\.o|$(BUILD_MODE_DIR)/$*.o|' > $@

$(BUILD_MODE_DIR)/examples/%.d: $(EXAMPLES_DIR)/%.c | $(BUILD_MODE_DIR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MM $< | sed 's|^.*\.o|$(BUILD_MODE_DIR)/examples/$*.o|' > $@