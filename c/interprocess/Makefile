CC       ?= gcc
CFLAGS   ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -pthread
LDFLAGS  ?= -pthread
PYTHON   ?= python3

BUILD_DIR  := build
INC_DIR    := include
SRC_DIR    := src
SINGLE_HDR := single_header/bipc.h
SHARED_LIB := $(BUILD_DIR)/libbipc.so

SRCS := \
	$(SRC_DIR)/bipc_shm.c \
	$(SRC_DIR)/bipc_sync.c \
	$(SRC_DIR)/bipc_managed.c \
	$(SRC_DIR)/bipc_mq.c

TEST_SRC        := tests/test_bipc.c
TEST_SHARED_BIN := $(BUILD_DIR)/test_shared
TEST_SINGLE_BIN := $(BUILD_DIR)/test_single_header

.PHONY: all shared single-header test clean

all: shared single-header

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(SHARED_LIB): $(SRCS) $(INC_DIR)/bipc.h $(SRC_DIR)/bipc_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -fPIC -fvisibility=hidden -DBIPC_SHARED_BUILD -shared -I$(INC_DIR) -I$(SRC_DIR) $(SRCS) -o $(SHARED_LIB) $(LDFLAGS)

shared: $(SHARED_LIB)

$(SINGLE_HDR): $(INC_DIR)/bipc.h $(SRC_DIR)/bipc_internal.h $(SRCS) tools/make_single_header.py
	$(PYTHON) tools/make_single_header.py

single-header: $(SINGLE_HDR)

test: all
	$(CC) $(CFLAGS) -I$(INC_DIR) $(TEST_SRC) -L$(BUILD_DIR) -lbipc -Wl,-rpath,'$$ORIGIN' -o $(TEST_SHARED_BIN) $(LDFLAGS)
	$(CC) $(CFLAGS) -DUSE_SINGLE_HEADER -Isingle_header $(TEST_SRC) -o $(TEST_SINGLE_BIN) $(LDFLAGS)
	@echo "=== Running test suite linked against compiled shared library (libbipc.so) ==="
	./$(TEST_SHARED_BIN)
	@echo "=== Running test suite compiled against single-header-only version (single_header/bipc.h) ==="
	./$(TEST_SINGLE_BIN)
	rm -f $(TEST_SHARED_BIN) $(TEST_SINGLE_BIN)

clean:
	rm -rf $(BUILD_DIR)
