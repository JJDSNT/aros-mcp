# Host build of the protocol core and its tests. AROS builds come with M1.
CC ?= gcc
M68K_CC ?= m68k-aros-gcc
WARN = -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
SAN = -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
CORE = $(wildcard src/core/*.c)
DEPS = $(CORE) $(wildcard src/core/*.h) tests/host/fixture.h
B = build

.PHONY: all test fuzz size-m68k clean
all: $(B)/test_core $(B)/fuzz $(B)/json_cli $(B)/posix_server

$(B)/%: tests/host/%.c $(DEPS)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE)

test: $(B)/test_core
	$(B)/test_core

fuzz: $(B)/fuzz
	$(B)/fuzz 300000

# Object sizes only: libgcc helpers and the transport are not included.
size-m68k:
	@mkdir -p $(B)/m68k
	for f in $(CORE); do $(M68K_CC) -std=c99 -Wall -m68000 -Os -fstack-usage -c $$f -o $(B)/m68k/$$(basename $$f .c).o || exit 1; done
	size -t $(B)/m68k/*.o || $(M68K_CC:gcc=size) -t $(B)/m68k/*.o

clean:
	rm -rf $(B)
