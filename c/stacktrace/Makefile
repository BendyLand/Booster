CC       ?= gcc
CFLAGS   ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -D_GNU_SOURCE
LDFLAGS  ?= -ldl
PYTHON   ?= python3

BUILD_DIR  := build
INC_DIR    := include
SRC_DIR    := src
SINGLE_HDR := single_header/bstack.h
SHARED_LIB := $(BUILD_DIR)/libbstack.so

SRCS := \
	$(SRC_DIR)/bstack_capture.c \
	$(SRC_DIR)/bstack_resolve.c \
	$(SRC_DIR)/bstack_safedump.c

TEST_SRC        := tests/test_bstack.c
TEST_SHARED_BIN := $(BUILD_DIR)/test_shared
TEST_SINGLE_BIN := $(BUILD_DIR)/test_single_header

.PHONY: all shared single-header test clean

all: shared single-header

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(SHARED_LIB): $(SRCS) $(INC_DIR)/bstack.h $(SRC_DIR)/bstack_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -fPIC -fvisibility=hidden -DBSTACK_SHARED_BUILD -shared -I$(INC_DIR) -I$(SRC_DIR) $(SRCS) -o $(SHARED_LIB) $(LDFLAGS)

shared: $(SHARED_LIB)

$(SINGLE_HDR): $(INC_DIR)/bstack.h $(SRC_DIR)/bstack_internal.h $(SRCS) tools/make_single_header.py
	$(PYTHON) tools/make_single_header.py

single-header: $(SINGLE_HDR)

test: all
	$(CC) $(CFLAGS) -D_GNU_SOURCE -rdynamic -I$(INC_DIR) $(TEST_SRC) -L$(BUILD_DIR) -lbstack -Wl,-rpath,'$$ORIGIN' -o $(TEST_SHARED_BIN) $(LDFLAGS)
	$(CC) $(CFLAGS) -D_GNU_SOURCE -rdynamic -DUSE_SINGLE_HEADER -Isingle_header $(TEST_SRC) -o $(TEST_SINGLE_BIN) $(LDFLAGS)
	@echo "=== Running test suite linked against compiled shared library (libbstack.so) ==="
	./$(TEST_SHARED_BIN)
	@echo "=== Running test suite compiled against single-header-only version (single_header/bstack.h) ==="
	./$(TEST_SINGLE_BIN)
	rm -f $(TEST_SHARED_BIN) $(TEST_SINGLE_BIN)

clean:
	rm -rf $(BUILD_DIR)
