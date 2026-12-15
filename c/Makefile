CC      ?= gcc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
SYS_LIBS := -lpthread -ldl -lrt -lm -rdynamic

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
	mqtt5 \
	multiprecision \
	process \
	program_options \
	qvm \
	random \
	redis \
	regex \
	stacktrace \
	unordered \
	url \
	uuid

SINGLE_INCS := $(foreach l,$(LIBS),-I$(l)/single_header)
PUBLIC_INCS := $(foreach l,$(LIBS),-I$(l)/include)
SHARED_SOS  := $(wildcard */build/lib*.so)
SHARED_FLAGS := $(foreach so,$(SHARED_SOS),-L$(abspath $(dir $(so))) -Wl,-rpath,$(abspath $(dir $(so))) -l$(patsubst lib%.so,%,$(notdir $(so))))

.PHONY: all test unity-test clean

all:
	@for dir in $(LIBS); do $(MAKE) -C $$dir all || exit 1; done

test: unity-test
	@for dir in $(LIBS); do $(MAKE) -C $$dir test || exit 1; done

unity-test:
	@echo "=== [1/3] 37-Header Unity Build (#define *_IMPLEMENTATION) with $(CC) ==="
	$(CC) $(CFLAGS) -DUNITY_SINGLE_IMPL $(SINGLE_INCS) unity_check.c $(SYS_LIBS) -o /tmp/booster_unity_impl
	/tmp/booster_unity_impl
	@echo "=== [2/3] 37-Header Unity Build (#define *_HEADER_ONLY) with $(CC) ==="
	$(CC) $(CFLAGS) -DUNITY_HEADER_ONLY $(SINGLE_INCS) unity_check.c $(SYS_LIBS) -o /tmp/booster_unity_ho
	/tmp/booster_unity_ho
	@echo "=== [3/3] 37-Shared-Library Unified Link (all 37 lib*.so) with $(CC) ==="
	$(CC) $(CFLAGS) $(PUBLIC_INCS) unity_check.c $(SHARED_FLAGS) $(SYS_LIBS) -o /tmp/booster_unity_shared
	/tmp/booster_unity_shared
	rm -f /tmp/booster_unity_impl /tmp/booster_unity_ho /tmp/booster_unity_shared
