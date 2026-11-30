# Host build of the protocol core and its tests. AROS builds come with M1.
CC ?= gcc
M68K_CC ?= m68k-aros-gcc
WARN = -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
SAN = -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
CORE = $(wildcard src/core/*.c)
DEPS = $(CORE) $(wildcard src/core/*.h) tests/host/fixture.h
B = build

.PHONY: all test fuzz size-m68k clean
NET = src/net/mcp_loop.c src/net/plat_posix.c
all: $(B)/mcpcall $(B)/test_client $(B)/test_core $(B)/test_pool $(B)/test_prov $(B)/test_ledger $(B)/test_park $(B)/test_parity $(B)/two_loops $(B)/two_loops_tsan $(B)/fuzz $(B)/json_cli $(B)/posix_server $(B)/posix_server_tsan

$(B)/mcpcall: src/app/mcpcall.c $(DEPS) src/net/mcp_call.c $(NET)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) src/net/mcp_call.c src/net/plat_posix.c -lpthread

$(B)/posix_server: tests/host/posix_server.c $(DEPS) $(NET) $(wildcard src/net/*.h)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) $(NET) -lpthread

$(B)/posix_server_tsan: tests/host/posix_server.c $(DEPS) $(NET) $(wildcard src/net/*.h)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -o $@ $< $(CORE) $(NET) -lpthread

$(B)/two_loops: tests/host/two_loops.c $(DEPS) $(NET) src/net/mcp_call.c $(wildcard src/net/*.h)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) $(NET) src/net/mcp_call.c -lpthread

$(B)/two_loops_tsan: tests/host/two_loops.c $(DEPS) $(NET) src/net/mcp_call.c $(wildcard src/net/*.h)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -o $@ $< $(CORE) $(NET) src/net/mcp_call.c -lpthread

$(B)/%: tests/host/%.c $(DEPS)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) -lpthread

test: $(B)/test_core $(B)/test_client $(B)/test_pool $(B)/test_prov $(B)/test_ledger $(B)/test_park $(B)/test_parity $(B)/two_loops
	$(B)/test_client
	$(B)/test_core
	$(B)/test_pool
	$(B)/test_prov
	$(B)/test_ledger
	$(B)/test_park
	$(B)/test_parity
	$(B)/two_loops

fuzz: $(B)/fuzz
	$(B)/fuzz 300000

# Object sizes only: libgcc helpers and the transport are not included.
size-m68k:
	@mkdir -p $(B)/m68k
	for f in $(CORE); do $(M68K_CC) -std=c99 -Wall -m68000 -Os -fstack-usage -c $$f -o $(B)/m68k/$$(basename $$f .c).o || exit 1; done
	size -t $(B)/m68k/*.o || $(M68K_CC:gcc=size) -t $(B)/m68k/*.o

clean:
	rm -rf $(B)
