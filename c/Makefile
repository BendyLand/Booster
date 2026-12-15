CC           ?= gcc
UNITY_CFLAGS ?= -std=c11 -O3 -Wall -Wextra -Wpedantic -Wshadow -Werror
PYTHON       ?= python3
SYS_LIBS     := -lpthread -ldl -lrt -lm -rdynamic
JOBS         ?= $(shell nproc 2>/dev/null || echo 4)

LIBS := \
	algorithm \
	asio \
	beast \
	bloom \
	charconv \
	circular_buffer \
	container \
	context \
	crc \
	date_time \
	dll \
	dynamic_bitset \
	endian \
	fiber \
	filesystem \
	geometry \
	graph \
	hash2 \
	heap \
	icl \
	int128 \
	interprocess \
	intrusive \
	json \
	lockfree \
	log \
	mqtt5 \
	multiprecision \
	process \
	program_options \
	qvm \
	random \
	redis \
	regex \
	sort \
	stacktrace \
	test \
	unordered \
	url \
	uuid

BUILD_TARGETS := $(addprefix build-,$(LIBS))
TEST_TARGETS  := $(addprefix test-,$(LIBS))
CLEAN_TARGETS := $(addprefix clean-,$(LIBS))

SINGLE_INCS  := $(foreach l,$(LIBS),-I$(l)/single_header)
PUBLIC_INCS  := $(foreach l,$(LIBS),-I$(l)/include)
SHARED_SOS   := $(foreach l,$(LIBS),$(wildcard $(l)/build/lib*.so))
SHARED_FLAGS := $(foreach so,$(SHARED_SOS),-L$(abspath $(dir $(so))) -Wl,-rpath,$(abspath $(dir $(so))) -l$(patsubst lib%.so,%,$(notdir $(so))))

.PHONY: all dist test test-modules unity-test clean $(BUILD_TARGETS) $(TEST_TARGETS) $(CLEAN_TARGETS)

all:
	@$(MAKE) --no-print-directory -j$(JOBS) $(BUILD_TARGETS)
	@$(PYTHON) tools/export_dist.py

$(BUILD_TARGETS): build-%:
	@$(MAKE) --no-print-directory -C $* all

dist:
	@$(PYTHON) tools/export_dist.py

test-modules:
	@$(MAKE) --no-print-directory -j$(JOBS) $(TEST_TARGETS)

$(TEST_TARGETS): test-%:
	@$(MAKE) --no-print-directory -C $* test

test: test-modules dist unity-test

unity-test: dist
	@echo "=== [1/4] 40-Header Unity Build (-O3 -Wshadow, *_IMPLEMENTATION) with $(CC) ==="
	$(CC) $(UNITY_CFLAGS) -DUNITY_SINGLE_IMPL $(SINGLE_INCS) tests/unity_all.c $(SYS_LIBS) -o /tmp/booster_unity_impl
	/tmp/booster_unity_impl
	@echo "=== [2/4] 40-Header Unity Build (-O3 -Wshadow, *_HEADER_ONLY) with $(CC) ==="
	$(CC) $(UNITY_CFLAGS) -DUNITY_HEADER_ONLY $(SINGLE_INCS) tests/unity_all.c $(SYS_LIBS) -o /tmp/booster_unity_ho
	/tmp/booster_unity_ho
	@echo "=== [3/4] Flat dist/include/booster.h Umbrella Build (-O3 -Wshadow) with $(CC) ==="
	$(CC) $(UNITY_CFLAGS) -DUNITY_UMBRELLA -Idist/include tests/unity_all.c $(SYS_LIBS) -o /tmp/booster_unity_umbrella
	/tmp/booster_unity_umbrella
	@echo "=== [4/4] 40-Shared-Library Unified Link (-O3 -Wshadow, all 40 lib*.so) with $(CC) ==="
	$(CC) $(UNITY_CFLAGS) $(PUBLIC_INCS) tests/unity_all.c $(SHARED_FLAGS) $(SYS_LIBS) -o /tmp/booster_unity_shared
	/tmp/booster_unity_shared
	rm -f /tmp/booster_unity_impl /tmp/booster_unity_ho /tmp/booster_unity_umbrella /tmp/booster_unity_shared

clean: $(CLEAN_TARGETS)
	rm -rf dist

$(CLEAN_TARGETS): clean-%:
	@$(MAKE) --no-print-directory -C $* clean
