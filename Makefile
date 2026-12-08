# Host build of the protocol core and its tests. AROS builds come with M1.
CC ?= gcc
M68K_CC ?= m68k-aros-gcc
WARN = -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
SAN = -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
CORE = $(wildcard src/core/*.c)
DEPS = $(CORE) $(wildcard src/core/*.h) tests/host/fixture.h
B = build

.PHONY: test-hub test-opencodetest-opencode-bridge test-auth test-auth-opencode test-era test-era-tls check-noalloc check-plain all test test-tls fuzz size-m68k clean
NET = src/net/mcp_loop.c src/net/plat_posix.c
all: $(B)/mcpcall $(B)/test_client $(B)/test_core $(B)/test_pool $(B)/test_prov $(B)/test_ledger $(B)/test_park $(B)/test_parity $(B)/test_start $(B)/test_clock $(B)/two_loops $(B)/two_loops_tsan $(B)/fuzz $(B)/json_cli $(B)/posix_server $(B)/posix_server_tsan

.PHONY: test-stdio
STDIO = src/transport/mcp_stdio.c
$(B)/stdio_peer: tests/host/stdio_peer.c $(DEPS) $(STDIO) src/transport/mcp_stdio.h
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(STDIO) $(CORE)
test-stdio: $(B)/stdio_peer
	python3 tests/host/stdio_check.py $(B)/stdio_peer

$(B)/mcpcall: src/app/mcpcall.c $(DEPS) src/net/mcp_call.c $(NET)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) src/net/mcp_call.c src/net/plat_posix.c -lpthread

$(B)/test_clock: tests/host/test_clock.c $(DEPS) $(NET) $(wildcard src/net/*.h)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -Wl,--wrap=plat_ms -o $@ $< $(CORE) $(NET) -lpthread

$(B)/test_start: tests/host/test_start.c $(DEPS) $(NET) $(wildcard src/net/*.h)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -Wl,--wrap=socket,--wrap=bind,--wrap=listen,--wrap=pipe,--wrap=pthread_create -o $@ $< $(CORE) $(NET) -lpthread

$(B)/posix_server: tests/host/posix_server.c $(DEPS) $(NET) $(wildcard src/net/*.h)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) $(NET) -lpthread

# ISSUE-0013: TLS over the AROS tree's mbedTLS sources, built for the host (tools/build-mbedtls.sh).
MBED = $(B)/mbed-host
$(MBED)/libmbedtls-mcp.a: src/net/mcp_tls_config.h src/net/threading_alt.h tools/build-mbedtls.sh
	tools/build-mbedtls.sh $(MBED) $(CC) ar
$(B)/posix_server_tls: tests/host/posix_server.c $(DEPS) $(NET) src/net/mcp_tls.c $(wildcard src/net/*.h) $(MBED)/libmbedtls-mcp.a
	$(CC) -std=c99 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -DMCP_TLS -DMCP_TLS_HOST \
	  -I$(MBED)/inc -I$(MBED)/src-include '-DMBEDTLS_CONFIG_FILE="mcp_tls_config.h"' -D_DEFAULT_SOURCE \
	  -o $@ $< $(CORE) $(NET) src/net/mcp_tls.c src/net/mcp_arena.c $(MBED)/libmbedtls-mcp.a -lpthread
TLSFLAGS = -DMCP_TLS -DMCP_TLS_HOST -I$(MBED)/inc -I$(MBED)/src-include '-DMBEDTLS_CONFIG_FILE="mcp_tls_config.h"' -D_DEFAULT_SOURCE
$(B)/tls_multi: tests/host/tls_multi.c $(DEPS) $(NET) src/net/mcp_tls.c src/net/mcp_arena.c $(wildcard src/net/*.h) $(MBED)/libmbedtls-mcp.a
	$(CC) -std=c99 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all $(TLSFLAGS) \
	  -o $@ $< $(CORE) $(NET) src/net/mcp_tls.c src/net/mcp_arena.c $(MBED)/libmbedtls-mcp.a -lpthread
# mbedTLS itself instrumented too, so that races inside it are seen.
MBEDT = $(B)/mbed-host-tsan
$(MBEDT)/libmbedtls-mcp.a: src/net/mcp_tls_config.h src/net/threading_alt.h tools/build-mbedtls.sh
	CFLAGS_EXTRA="-fsanitize=thread -g" tools/build-mbedtls.sh $(MBEDT) $(CC) ar
$(B)/tls_multi_tsan: tests/host/tls_multi.c $(DEPS) $(NET) src/net/mcp_tls.c src/net/mcp_arena.c $(wildcard src/net/*.h) $(MBEDT)/libmbedtls-mcp.a
	$(CC) -std=c99 -Wall -Wextra -Werror -g -O1 -fsanitize=thread $(subst $(MBED),$(MBEDT),$(TLSFLAGS)) \
	  -o $@ $< $(CORE) $(NET) src/net/mcp_tls.c src/net/mcp_arena.c $(MBEDT)/libmbedtls-mcp.a -lpthread
# T4: the TLS client (mcp_call_tls over mcp_tls_client).
$(B)/tls_client: tests/host/tls_client.c $(DEPS) $(NET) src/net/mcp_call.c src/net/mcp_tls.c src/net/mcp_arena.c $(wildcard src/net/*.h) $(MBED)/libmbedtls-mcp.a
	$(CC) -std=c99 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all $(TLSFLAGS) \
	  -o $@ $< $(CORE) $(NET) src/net/mcp_call.c src/net/mcp_tls.c src/net/mcp_arena.c $(MBED)/libmbedtls-mcp.a -lpthread
$(B)/tls_client_tsan: tests/host/tls_client.c $(DEPS) $(NET) src/net/mcp_call.c src/net/mcp_tls.c src/net/mcp_arena.c $(wildcard src/net/*.h) $(MBEDT)/libmbedtls-mcp.a
	$(CC) -std=c99 -Wall -Wextra -Werror -g -O1 -fsanitize=thread $(subst $(MBED),$(MBEDT),$(TLSFLAGS)) \
	  -o $@ $< $(CORE) $(NET) src/net/mcp_call.c src/net/mcp_tls.c src/net/mcp_arena.c $(MBEDT)/libmbedtls-mcp.a -lpthread

# Needs the mbedTLS sources of an AROS build (tools/build-mbedtls.sh); not part of "make test".
test-tls: $(B)/posix_server_tls $(B)/tls_multi $(B)/tls_multi_tsan $(B)/tls_client $(B)/tls_client_tsan
	SAN="DNS:localhost,IP:127.0.0.1" sh tests/tls/mkkeys.sh $(B)/tlskeys-host >/dev/null 2>&1
	python3 tests/host/tls_check.py $(B)/posix_server_tls $(B)/tlskeys-host
	python3 tests/host/tls_multi_check.py $(B)/tls_multi $(B)/tlskeys-host
	TLS_MULTI_MIN=8 TSAN_OPTIONS=halt_on_error=1 setarch $$(uname -m) -R python3 tests/host/tls_multi_check.py $(B)/tls_multi_tsan $(B)/tlskeys-host
	python3 tests/host/tls_client_check.py $(B)/tls_client $(B)/posix_server_tls $(B)/tlskeys-host
	TSAN_OPTIONS=halt_on_error=1 setarch $$(uname -m) -R python3 tests/host/tls_client_check.py $(B)/tls_client_tsan $(B)/posix_server_tls $(B)/tlskeys-host

# OpenCode pilot step 2: the client-MCP attachment against the pinned engine binary, test-only and
# opt-in. OPENCODE=path to `opencode` v2.4.5 (release asset opencode-linux-x64.tar.gz, sha256 in
# tests/opencode/run_pilot.sh); isolated HOME/XDG, 127.0.0.1 only, a local fake model.
OCPY = $(B)/oc-venv/bin/python
$(OCPY):
	uv venv -q $(B)/oc-venv && uv pip install -q --python $(OCPY) "websockets==17.4"
test-opencode: $(OCPY)
	@test -n "$(OPENCODE)" || { echo "set OPENCODE=path/to/opencode (v2.4.5)"; exit 2; }
	sh tests/opencode/run_pilot.sh "$(OPENCODE)" $(B)/oc-pilot $(OCPY)

# OpenCode4Aros reference integration (examples/opencode4aros): its unit test runs in `make test`;
# the bridge links libcurl and the port's oc_ws, so it is built and benched by that directory's
# Makefile (make -C examples/opencode4aros deps-host host check OPENCODE=...).
$(B)/test_oca: tests/host/test_oca.c examples/opencode4aros/server/oca_core.c $(wildcard examples/opencode4aros/server/*.h) $(DEPS)
	$(CC) $(WARN) $(SAN) -D_DEFAULT_SOURCE -o $@ $< examples/opencode4aros/server/oca_core.c $(CORE)
test-opencode-bridge: $(OCPY) $(B)/posix_server
	$(MAKE) -C examples/opencode4aros deps-host host check OPENCODE="$(OPENCODE)"

# ISSUE-0021: dual-era against reference SDKs, test-only and opt-in (needs network the first time):
# Python mcp 2.3.0 (dual-era) in build/era-venv, the TypeScript SDK (legacy) in build/era-node.
ERAPY = $(B)/era-venv/bin/python
$(ERAPY):
	uv venv -q $(B)/era-venv && uv pip install -q --python $(ERAPY) "mcp==2.3.0" "mcp-types==2.3.0"
$(B)/era-node/node_modules:
	mkdir -p $(B)/era-node && cd $(B)/era-node && npm init -y >/dev/null && \
	  npm install --silent @modelcontextprotocol/sdk@1.32.2 @modelcontextprotocol/server-everything@2026.8.31
.PHONY: test-stdio-sdk
test-stdio-sdk: $(B)/stdio_peer $(B)/era-node/node_modules
	cp tests/host/stdio_sdk.mjs $(B)/era-node/stdio_sdk.mjs
	python3 tests/host/stdio_check.py $(B)/stdio_peer $(B)/era-node/stdio_sdk.mjs
# D2: the client, kept across runs (ASan, TSAN; TLS in a build with mbedTLS, in test-era-tls).
$(B)/era_client: tests/host/era_client.c $(DEPS) $(NET) src/net/mcp_call.c $(wildcard src/net/*.h)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) $(NET) src/net/mcp_call.c -lpthread
$(B)/era_client_tsan: tests/host/era_client.c $(DEPS) $(NET) src/net/mcp_call.c $(wildcard src/net/*.h)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -o $@ $< $(CORE) $(NET) src/net/mcp_call.c -lpthread
$(B)/era_client_tls: tests/host/era_client.c $(DEPS) $(NET) src/net/mcp_call.c src/net/mcp_tls.c src/net/mcp_arena.c $(wildcard src/net/*.h) $(MBED)/libmbedtls-mcp.a
	$(CC) -std=c99 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all $(TLSFLAGS) \
	  -o $@ $< $(CORE) $(NET) src/net/mcp_call.c src/net/mcp_tls.c src/net/mcp_arena.c $(MBED)/libmbedtls-mcp.a -lpthread
test-era: $(B)/posix_server $(B)/era_client $(B)/era_client_tsan $(ERAPY) $(B)/era-node/node_modules
	$(ERAPY) tests/host/era_check.py $(B)/posix_server
	$(ERAPY) tests/host/era_client_check.py $(B)/era_client $(B)/posix_server
	TSAN_OPTIONS=halt_on_error=1 setarch $$(uname -m) -R $(ERAPY) tests/host/era_client_check.py $(B)/era_client_tsan $(B)/posix_server
test-era-tls: $(B)/era_client_tls $(B)/posix_server_tls
	python3 tests/host/era_tls_check.py $(B)/era_client_tls $(B)/posix_server_tls
# ADR 015: Bearer over TLS on the endpoint (ASan/UBSan builds); with OPENCODE, the engine against it
# and the bridge's pairing (tests/opencode/pair_check.py).
test-auth: $(B)/era_client_tls $(B)/posix_server_tls $(B)/posix_server
	python3 tests/host/auth_endpoint_check.py $(B)/era_client_tls $(B)/posix_server_tls $(B)/posix_server
test-auth-opencode: $(OCPY) $(B)/posix_server_tls
	$(MAKE) -C examples/opencode4aros host
	$(OCPY) tests/opencode/pair_check.py "$(OPENCODE)" build/oc4a/out/ocabridge $(B)/posix_server_tls

$(B)/posix_server_tsan: tests/host/posix_server.c $(DEPS) $(NET) $(wildcard src/net/*.h)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -o $@ $< $(CORE) $(NET) -lpthread

$(B)/test_disc: tests/host/test_disc.c src/core/mcp_disc.c src/core/mcp_disc.h
	$(CC) $(WARN) $(SAN) -o $@ tests/host/test_disc.c src/core/mcp_disc.c

$(B)/test_srvlist: tests/host/test_srvlist.c src/core/mcp_srvlist.c src/core/mcp_srvlist.h src/core/mcp_disc.c src/core/mcp_disc.h
	$(CC) $(WARN) $(SAN) -o $@ tests/host/test_srvlist.c src/core/mcp_srvlist.c src/core/mcp_disc.c

$(B)/test_secopt: tests/host/test_secopt.c src/app/mcp_secopt.c src/app/mcp_secopt.h
	$(CC) $(WARN) $(SAN) -o $@ tests/host/test_secopt.c src/app/mcp_secopt.c

$(B)/test_srvcfg: tests/host/test_srvcfg.c src/core/mcp_srvcfg.c src/core/mcp_srvcfg.h src/core/mcp_srvlist.c src/core/mcp_disc.c
	$(CC) $(WARN) $(SAN) -o $@ tests/host/test_srvcfg.c src/core/mcp_srvcfg.c src/core/mcp_srvlist.c src/core/mcp_disc.c

$(B)/test_arena: tests/host/test_arena.c src/net/mcp_arena.c src/net/mcp_arena.h
	$(CC) -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -o $@ tests/host/test_arena.c src/net/mcp_arena.c
$(B)/two_loops: tests/host/two_loops.c $(DEPS) $(NET) src/net/mcp_call.c $(wildcard src/net/*.h)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) $(NET) src/net/mcp_call.c -lpthread

$(B)/two_loops_tsan: tests/host/two_loops.c $(DEPS) $(NET) src/net/mcp_call.c $(wildcard src/net/*.h)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -o $@ $< $(CORE) $(NET) src/net/mcp_call.c -lpthread

# ISSUE-0024 O9: several remote servers at once (mcp_hub), against posix_server processes.
HUB = src/net/mcp_hub.c src/net/mcp_hub_host.c src/net/mcp_call.c
$(B)/test_hub: tests/host/test_hub.c $(DEPS) $(NET) $(HUB) $(wildcard src/net/*.h)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) $(NET) $(HUB) -lpthread
$(B)/test_hub_tsan: tests/host/test_hub.c $(DEPS) $(NET) $(HUB) $(wildcard src/net/*.h)
	$(CC) $(WARN) -g -O1 -fsanitize=thread -o $@ $< $(CORE) $(NET) $(HUB) -lpthread
test-hub: $(B)/test_hub $(B)/test_hub_tsan $(B)/posix_server
	$(B)/test_hub $(B)/posix_server
	TSAN_OPTIONS=halt_on_error=1 setarch $$(uname -m) -R $(B)/test_hub_tsan $(B)/posix_server

# The models find by invariant: optimised, no sanitizers.
$(B)/test_prov $(B)/test_ledger $(B)/test_park: $(B)/%: tests/host/%.c $(DEPS)
	@mkdir -p $(B)
	$(CC) $(WARN) -O2 -o $@ $< $(CORE)

$(B)/%: tests/host/%.c $(DEPS)
	@mkdir -p $(B)
	$(CC) $(WARN) $(SAN) -o $@ $< $(CORE) -lpthread

test: $(B)/test_secopt $(B)/test_disc $(B)/test_srvlist $(B)/test_srvcfg $(B)/test_oca $(B)/test_arena $(B)/test_arda $(B)/test_core $(B)/test_client $(B)/test_pool $(B)/test_prov $(B)/test_ledger $(B)/test_park $(B)/test_parity $(B)/test_start $(B)/test_clock $(B)/two_loops
	$(B)/test_disc
	$(B)/test_srvlist
	$(B)/test_secopt
	$(B)/test_srvcfg
	$(B)/test_oca
	$(B)/test_arda
	$(B)/test_client
	$(B)/test_core
	$(B)/test_pool
	$(B)/test_prov
	$(B)/test_ledger
	$(B)/test_park
	$(B)/test_parity
	$(B)/test_start
	$(B)/test_clock
	$(B)/two_loops
	$(B)/test_arena

# The server allocates nothing: not while it runs, so nothing can fail for it there.
check-noalloc:
	@mkdir -p $(B)
	for f in src/core/*.c src/net/mcp_loop.c src/net/mcp_call.c; do $(CC) -std=gnu99 -O2 -c -o $(B)/na.o $$f || exit 1; nm -u $(B)/na.o | grep -E " (malloc|calloc|realloc|free|AllocMem|AllocVec|strdup)$$" && exit 1; done; true

# A program of plain callbacks must not link sessions, accounts or quarantine.
check-plain:
	@mkdir -p $(B)
	$(CC) -std=gnu99 -O2 -c -o $(B)/pl_loop.o src/net/mcp_loop.c
	$(CC) -std=gnu99 -O2 -c -o $(B)/pl_server.o src/core/mcp_server.c
	$(CC) -std=gnu99 -O2 -c -o $(B)/pl_pool.o src/core/mcp_pool.c
	$(CC) -std=gnu99 -O2 -c -o $(B)/pl_dispatch.o src/core/mcp_dispatch.c
	! nm -u $(B)/pl_loop.o $(B)/pl_server.o $(B)/pl_pool.o $(B)/pl_dispatch.o | grep -E 'mcp_(prov|host)_'
	$(CC) -std=gnu99 -O2 -w -DPLAIN -o $(B)/plainbench tests/bench/provbench.c src/net/plat_posix.c src/core/mcp_json.c src/core/mcp_schema.c src/core/mcp_server.c src/core/mcp_pool.c -lpthread
	! nm $(B)/plainbench | grep -E 'mcp_(prov|host)_'

fuzz: $(B)/fuzz
	$(B)/fuzz 300000

# Object sizes only: libgcc helpers and the transport are not included.
size-m68k:
	@mkdir -p $(B)/m68k
	for f in $(CORE); do $(M68K_CC) -std=c99 -Wall -m68000 -Os -fstack-usage -c $$f -o $(B)/m68k/$$(basename $$f .c).o || exit 1; done
	size -t $(B)/m68k/*.o || $(M68K_CC:gcc=size) -t $(B)/m68k/*.o

clean:
	rm -rf $(B)

# The ARDA client (ISSUE-0018): built from its own files only, nothing of the MCP core; and the
# check that it stays so.
$(B)/test_arda: tests/host/test_arda.c src/arda/arda_proto.c src/arda/arda_proto.h
	$(CC) $(WARN) $(SAN) -o $@ tests/host/test_arda.c src/arda/arda_proto.c
	@! nm $@ | grep -q ' mcp_' || { echo "the ARDA client links something of MCP"; exit 1; }
