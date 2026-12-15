CC       ?= gcc
CFLAGS   ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
LDFLAGS  ?= -lm
PYTHON   ?= python3

BUILD_DIR  := build
INC_DIR    := include
SRC_DIR    := src
SINGLE_HDR := single_header/bqvm.h
SHARED_LIB := $(BUILD_DIR)/libbqvm.so

SRCS := \
	$(SRC_DIR)/bqvm_vec.c \
	$(SRC_DIR)/bqvm_mat.c \
	$(SRC_DIR)/bqvm_quat.c

TEST_SRC        := tests/test_bqvm.c
TEST_SHARED_BIN := $(BUILD_DIR)/test_shared
TEST_SINGLE_BIN := $(BUILD_DIR)/test_single_header

.PHONY: all shared single-header test clean

all: shared single-header

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(SHARED_LIB): $(SRCS) $(INC_DIR)/bqvm.h $(SRC_DIR)/bqvm_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -fPIC -fvisibility=hidden -DBQVM_SHARED_BUILD -shared -I$(INC_DIR) -I$(SRC_DIR) $(SRCS) $(LDFLAGS) -o $(SHARED_LIB)

shared: $(SHARED_LIB)

$(SINGLE_HDR): $(INC_DIR)/bqvm.h $(SRC_DIR)/bqvm_internal.h $(SRCS) tools/make_single_header.py
	$(PYTHON) tools/make_single_header.py

single-header: $(SINGLE_HDR)

test: all
	$(CC) $(CFLAGS) -I$(INC_DIR) $(TEST_SRC) -L$(BUILD_DIR) -lbqvm -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $(TEST_SHARED_BIN)
	$(CC) $(CFLAGS) -DUSE_SINGLE_HEADER -Isingle_header $(TEST_SRC) $(LDFLAGS) -o $(TEST_SINGLE_BIN)
	@echo "=== Running test suite linked against compiled shared library (libbqvm.so) ==="
	./$(TEST_SHARED_BIN)
	@echo "=== Running test suite compiled against single-header-only version (single_header/bqvm.h) ==="
	./$(TEST_SINGLE_BIN)
	rm -f $(TEST_SHARED_BIN) $(TEST_SINGLE_BIN)

clean:
	rm -rf $(BUILD_DIR)
