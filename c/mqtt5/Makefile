CC       ?= gcc
CFLAGS   ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
PYTHON   ?= python3

BUILD_DIR  := build
INC_DIR    := include
SRC_DIR    := src
SINGLE_HDR := single_header/bmqtt5.h
SHARED_LIB := $(BUILD_DIR)/libbmqtt5.so

SRCS := \
	$(SRC_DIR)/bmqtt5_primitives.c \
	$(SRC_DIR)/bmqtt5_packets.c \
	$(SRC_DIR)/bmqtt5_session.c

TEST_SRC        := tests/test_bmqtt5.c
TEST_SHARED_BIN := $(BUILD_DIR)/test_shared
TEST_SINGLE_BIN := $(BUILD_DIR)/test_single_header

.PHONY: all shared single-header test clean

all: shared single-header

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(SHARED_LIB): $(SRCS) $(INC_DIR)/bmqtt5.h $(SRC_DIR)/bmqtt5_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -fPIC -fvisibility=hidden -DBMQTT5_SHARED_BUILD -shared -I$(INC_DIR) -I$(SRC_DIR) $(SRCS) -o $(SHARED_LIB)

shared: $(SHARED_LIB)

$(SINGLE_HDR): $(INC_DIR)/bmqtt5.h $(SRC_DIR)/bmqtt5_internal.h $(SRCS) tools/make_single_header.py
	$(PYTHON) tools/make_single_header.py

single-header: $(SINGLE_HDR)

test: all
	$(CC) $(CFLAGS) -I$(INC_DIR) $(TEST_SRC) -L$(BUILD_DIR) -lbmqtt5 -Wl,-rpath,'$$ORIGIN' -o $(TEST_SHARED_BIN)
	$(CC) $(CFLAGS) -DUSE_SINGLE_HEADER -Isingle_header $(TEST_SRC) -o $(TEST_SINGLE_BIN)
	@echo "=== Running test suite linked against compiled shared library (libbmqtt5.so) ==="
	./$(TEST_SHARED_BIN)
	@echo "=== Running test suite compiled against single-header-only version (single_header/bmqtt5.h) ==="
	./$(TEST_SINGLE_BIN)
	rm -f $(TEST_SHARED_BIN) $(TEST_SINGLE_BIN)

clean:
	rm -rf $(BUILD_DIR)
