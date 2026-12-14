CC       ?= gcc
CFLAGS   ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -pthread
PYTHON   ?= python3

BUILD_DIR  := build
INC_DIR    := include
SRC_DIR    := src
SINGLE_HDR := single_header/bunord.h
SHARED_LIB := $(BUILD_DIR)/libbunord.so

SRCS := \
	$(SRC_DIR)/bunord_hash.c \
	$(SRC_DIR)/bunord_flat.c \
	$(SRC_DIR)/bunord_node.c \
	$(SRC_DIR)/bunord_concurrent.c

TEST_SRC        := tests/test_bunord.c
TEST_SHARED_BIN := $(BUILD_DIR)/test_shared
TEST_SINGLE_BIN := $(BUILD_DIR)/test_single_header

.PHONY: all shared single-header test clean

all: shared single-header

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(SHARED_LIB): $(SRCS) $(INC_DIR)/bunord.h $(SRC_DIR)/bunord_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -fPIC -fvisibility=hidden -DBUNORD_SHARED_BUILD -shared -I$(INC_DIR) -I$(SRC_DIR) $(SRCS) -o $(SHARED_LIB)

shared: $(SHARED_LIB)

$(SINGLE_HDR): $(INC_DIR)/bunord.h $(SRC_DIR)/bunord_internal.h $(SRCS) tools/make_single_header.py
	$(PYTHON) tools/make_single_header.py

single-header: $(SINGLE_HDR)

test: all
	$(CC) $(CFLAGS) -I$(INC_DIR) $(TEST_SRC) -L$(BUILD_DIR) -lbunord -Wl,-rpath,'$$ORIGIN' -o $(TEST_SHARED_BIN)
	$(CC) $(CFLAGS) -DUSE_SINGLE_HEADER -Isingle_header $(TEST_SRC) -o $(TEST_SINGLE_BIN)
	@echo "=== Running test suite linked against compiled shared library (libbunord.so) ==="
	./$(TEST_SHARED_BIN)
	@echo "=== Running test suite compiled against single-header-only version (single_header/bunord.h) ==="
	./$(TEST_SINGLE_BIN)
	rm -f $(TEST_SHARED_BIN) $(TEST_SINGLE_BIN)

clean:
	rm -rf $(BUILD_DIR)
