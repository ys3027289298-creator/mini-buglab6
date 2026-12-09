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
	$(CC) $(CFLAGS) $< $(OBJS) $(LDFLAGS) -lpthread -o $@

run: all
	@for t in $(TESTS); do echo "== $$t"; ./$$t; echo "exit=$$?"; done

# ---- iosub 验收标准 5：延迟闸门（必须 -O2、无 sanitizer 插桩） ----
BENCH_IOSUB := build/bench_iosub
bench-iosub: $(BENCH_IOSUB)
	./$(BENCH_IOSUB)

$(BENCH_IOSUB): tests/bench_iosub.c src/iosub.c include/iosub.h | build/$(MODE)
	$(CC) -O2 -DNDEBUG -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -Iinclude \
		tests/bench_iosub.c src/iosub.c -o $@

# ---- 服务端读写路径使用的 C 异步提交队列（Python ctypes 加载） ----
LIBIOSUB := build/libiosub.so
libiosub: $(LIBIOSUB)

$(LIBIOSUB): src/iosub.c include/iosub.h | build/$(MODE)
	$(CC) -O2 -fPIC -DNDEBUG -D_POSIX_C_SOURCE=200809L -std=c11 -Wall -Wextra -Iinclude \
		-shared src/iosub.c -o $@

# ---- 服务端：HTTP 接口 + SQLite 请求表 + 前端进度页 ----
server: libiosub
	python3 server/server.py --host 127.0.0.1 --port $${PORT:-18080} --cap $${IOQ_CAP:-64}

e2e-iosub: libiosub
	python3 server/e2e_check.py

# ---- 一键验收：ASan 八条验收测试 + O2 纳秒闸门 + 编译期容量覆盖 + 服务端 E2E ----
verify-iosub:
	bash scripts/verify_iosub.sh

clean:
	rm -rf build server/data

-include $(wildcard build/*/*.d)

.PHONY: all run clean bench-iosub libiosub server e2e-iosub verify-iosub
