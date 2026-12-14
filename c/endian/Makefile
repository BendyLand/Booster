CC       ?= gcc
CFLAGS   ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
LDFLAGS  ?=
PYTHON   ?= python3

BUILD_DIR  := build
INC_DIR    := include
SRC_DIR    := src
SINGLE_HDR := single_header/bendian.h
SHARED_LIB := $(BUILD_DIR)/libbendian.so

SRCS := \
	$(SRC_DIR)/bendian.c

TEST_SRC        := tests/test_bendian.c
TEST_SHARED_BIN := $(BUILD_DIR)/test_shared
TEST_SINGLE_BIN := $(BUILD_DIR)/test_single_header

.PHONY: all shared single-header test clean

all: shared single-header

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(SHARED_LIB): $(SRCS) $(INC_DIR)/bendian.h $(SRC_DIR)/bendian_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -fPIC -fvisibility=hidden -DBENDIAN_SHARED_BUILD -shared -I$(INC_DIR) -I$(SRC_DIR) $(SRCS) $(LDFLAGS) -o $(SHARED_LIB)

shared: $(SHARED_LIB)

$(SINGLE_HDR): $(INC_DIR)/bendian.h $(SRC_DIR)/bendian_internal.h $(SRCS) tools/make_single_header.py
	$(PYTHON) tools/make_single_header.py

single-header: $(SINGLE_HDR)

test: all
	$(CC) $(CFLAGS) -I$(INC_DIR) $(TEST_SRC) -L$(BUILD_DIR) -lbendian -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $(TEST_SHARED_BIN)
	$(CC) $(CFLAGS) -DUSE_SINGLE_HEADER -Isingle_header $(TEST_SRC) $(LDFLAGS) -o $(TEST_SINGLE_BIN)
	@echo "=== Running test suite linked against compiled shared library (libbendian.so) ==="
	./$(TEST_SHARED_BIN)
	@echo "=== Running test suite compiled against single-header-only version (single_header/bendian.h) ==="
	./$(TEST_SINGLE_BIN)
	rm -f $(TEST_SHARED_BIN) $(TEST_SINGLE_BIN)

clean:
	rm -rf $(BUILD_DIR)
