CC ?= gcc
BASE ?= -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -Iinclude -g -MMD
MODE ?= asan
ifeq ($(MODE),asan)
SAN := -fsanitize=address,undefined -fno-omit-frame-pointer
else ifeq ($(MODE),tsan)
SAN := -fsanitize=thread
else
SAN :=
endif
CFLAGS := $(BASE) $(SAN)
LDFLAGS := $(SAN)

SRCS := $(wildcard src/*.c)
OBJS := $(SRCS:src/%.c=build/$(MODE)/%.o)
TESTS := $(patsubst tests/test_%.c,build/$(MODE)/test_%,$(wildcard tests/test_*.c))

all: $(TESTS)

build/$(MODE):
	mkdir -p build/$(MODE)

build/$(MODE)/%.o: src/%.c | build/$(MODE)
	$(CC) $(CFLAGS) -c $< -o $@

build/$(MODE)/test_%: tests/test_%.c $(OBJS) | build/$(MODE)
	$(CC) $(CFLAGS) $< $(OBJS) $(LDFLAGS) -lpthread -lm -o $@

run: all
	@fail=0; for t in $(TESTS); do echo "== $$t"; ./$$t; rc=$$?; echo "exit=$$rc"; [ $$rc -ne 0 ] && fail=1; done; exit $$fail

# 基数指标的严格构建：-O2 下强制 20ns 单条加入门（asan 默认构建只实测不卡门）。
verify-hll:
	mkdir -p build
	$(CC) -D_POSIX_C_SOURCE=200809L -std=c11 -O2 -Wall -Wextra -Iinclude \
		tests/test_hll.c src/hll.c -lm -o build/hll_verify_opt
	./build/hll_verify_opt

clean:
	rm -rf build

-include $(wildcard build/*/*.d)

# 各 test_* 目标通过模式规则链接 $(OBJS)，GNU make 会把这些对象当成中间文件
# 在链接后清掉，导致 make run 每个测试都全量重编；声明为宝贵文件保留它们。
.PRECIOUS: $(OBJS)

.PHONY: all run clean verify-hll
