# OpenCode4Aros reference integration: builds and checks. Run from this directory or with
# make -C examples/opencode4aros. Everything goes under build/oc4a of the aros-mcp root.
#
#   make deps-host          libcurl for the host (WebSockets, system OpenSSL) and the port's sources
#   make host               the bridge on the host: ocabridge (ASan/UBSan), ocabridge_tsan, test_oca
#   make test               test_oca (unit)
#   make check OPENCODE=... the host bench against the pinned engine, ASan/UBSan then TSAN
#   make deps-aros          OpenSSL and libcurl for AROS x86_64, as the port builds them, and jansson
#   make aros               mcpattach for AROS x86_64 (with mcp.library and mcpserver of this tree)
#   make port               the port's source, patched (patches/), in build/oc4a/port-patched
#   make port-aros          the patched OpenCode app for AROS x86_64, and its catalogs
#
# AROS_CC (the x86_64 cross gcc) and AROS_SDK (the matching .../AROS/Developer) for the AROS targets.
ROOT   := $(abspath ../..)
OC4A   := $(ROOT)/build/oc4a
OUT    := $(OC4A)/out
PORT   := $(OC4A)/port
PPORT  := $(OC4A)/port-patched
CURLH  := $(OC4A)/host
# AROS_ARCH: x86_64 (default) or m68k, for deps.sh aros and the aros target.
AROS_ARCH ?= x86_64
CURLA  := $(OC4A)/aros-$(AROS_ARCH)
DEPS   := sh deps/deps.sh
CC     ?= gcc

WARN   := -std=c99 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
SAN    := -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all
TSAN   := -g -O1 -fsanitize=thread
CORE   := $(wildcard $(ROOT)/src/core/*.c)
BRIDGE := server/oca_core.c server/oca_bridge.c server/oca_link.c
HOSTC  := server/oca_caller_host.c $(ROOT)/src/net/mcp_call.c $(ROOT)/src/net/plat_posix.c
PORTW  := $(PORT)/ocore/src/oc_ws.c $(PORT)/ocore/src/oc_sys.c
INC    := -I$(PORT)/ocore/include -I$(CURLH)/include
LIBS   := -L$(CURLH)/lib -lcurl -lssl -lcrypto -lpthread
HDRS   := $(wildcard server/*.h)
# O5.1: the host bridge speaks TLS to the native endpoint (OCA_NATIVE_CA) through aros-mcp's own
# client (src/net/mcp_tls.c over the private mbedTLS the root Makefile builds), as mcp.library does
# on AROS through mcptls.library. Compiled with the root's flags, once per sanitizer.
MBED   := $(ROOT)/build/mbed-host
MBEDT  := $(ROOT)/build/mbed-host-tsan
TLSF   := -DMCP_TLS -DMCP_TLS_HOST '-DMBEDTLS_CONFIG_FILE="mcp_tls_config.h"' -D_DEFAULT_SOURCE
TLSSRC := $(ROOT)/src/net/mcp_tls.c $(ROOT)/src/net/mcp_arena.c

.PHONY: deps-host deps-aros host test check check-multi aros port port-aros port-catalogs clean
deps-host:
	$(DEPS) fetch host port
deps-aros:
	$(DEPS) fetch aros jansson port

$(OUT):
	mkdir -p $@

# The port's files as they are (no -Werror, no -Wconversion: not ours), once per sanitizer.
$(OUT)/port-%.o: $(PORT)/ocore/src/%.c | $(OUT)
	$(CC) -std=gnu99 -D_GNU_SOURCE $(SAN) $(INC) -c -o $@ $<
$(OUT)/port-tsan-%.o: $(PORT)/ocore/src/%.c | $(OUT)
	$(CC) -std=gnu99 -D_GNU_SOURCE $(TSAN) $(INC) -c -o $@ $<

$(MBED)/libmbedtls-mcp.a $(MBEDT)/libmbedtls-mcp.a:
	$(MAKE) -C $(ROOT) $@
$(OUT)/tls.a: $(TLSSRC) $(MBED)/libmbedtls-mcp.a | $(OUT)
	rm -rf $(OUT)/tls && mkdir -p $(OUT)/tls && cd $(OUT)/tls && \
	  for f in $(TLSSRC); do $(CC) -std=c99 -Wall -Wextra -Werror $(SAN) $(TLSF) -I$(MBED)/inc -I$(MBED)/src-include -c $$f || exit 1; done && \
	  cp $(MBED)/libmbedtls-mcp.a $@ && ar rs $@ *.o
$(OUT)/tls-tsan.a: $(TLSSRC) $(MBEDT)/libmbedtls-mcp.a | $(OUT)
	rm -rf $(OUT)/tlst && mkdir -p $(OUT)/tlst && cd $(OUT)/tlst && \
	  for f in $(TLSSRC); do $(CC) -std=c99 -Wall -Wextra -Werror $(TSAN) $(TLSF) -I$(MBEDT)/inc -I$(MBEDT)/src-include -c $$f || exit 1; done && \
	  cp $(MBEDT)/libmbedtls-mcp.a $@ && ar rs $@ *.o

$(OUT)/ocabridge: server/ocabridge.c $(BRIDGE) $(HOSTC) $(HDRS) $(OUT)/port-oc_ws.o $(OUT)/port-oc_sys.o $(OUT)/tls.a
	$(CC) $(WARN) $(SAN) -DMCP_TLS $(INC) -o $@ server/ocabridge.c $(BRIDGE) $(HOSTC) $(CORE) $(OUT)/port-oc_ws.o $(OUT)/port-oc_sys.o $(OUT)/tls.a $(LIBS)
$(OUT)/ocabridge_tsan: server/ocabridge.c $(BRIDGE) $(HOSTC) $(HDRS) $(OUT)/port-tsan-oc_ws.o $(OUT)/port-tsan-oc_sys.o $(OUT)/tls-tsan.a
	$(CC) $(WARN) $(TSAN) -DMCP_TLS $(INC) -o $@ server/ocabridge.c $(BRIDGE) $(HOSTC) $(CORE) $(OUT)/port-tsan-oc_ws.o $(OUT)/port-tsan-oc_sys.o $(OUT)/tls-tsan.a $(LIBS)
$(OUT)/ocabridge_tsan.sh: $(OUT)/ocabridge_tsan
	printf '#!/bin/sh\nTSAN_OPTIONS=halt_on_error=1 exec setarch $$(uname -m) -R "$$(dirname "$$0")/ocabridge_tsan" "$$@"\n' > $@ && chmod +x $@
# O9: the bridge for several remote servers (oca_multi over the generic mcp_hub).
MULTI  := server/oca_core.c server/oca_multi.c server/oca_link.c $(ROOT)/src/net/mcp_hub.c
MHOSTC := $(ROOT)/src/net/mcp_hub_host.c $(ROOT)/src/net/mcp_call.c $(ROOT)/src/net/plat_posix.c
$(OUT)/ocamulti: server/ocamulti.c $(MULTI) $(MHOSTC) $(HDRS) $(OUT)/port-oc_ws.o $(OUT)/port-oc_sys.o $(OUT)/tls.a
	$(CC) $(WARN) $(SAN) -DMCP_TLS $(INC) -o $@ server/ocamulti.c $(MULTI) $(MHOSTC) $(CORE) $(OUT)/port-oc_ws.o $(OUT)/port-oc_sys.o $(OUT)/tls.a $(LIBS)
$(OUT)/ocamulti_tsan: server/ocamulti.c $(MULTI) $(MHOSTC) $(HDRS) $(OUT)/port-tsan-oc_ws.o $(OUT)/port-tsan-oc_sys.o $(OUT)/tls-tsan.a
	$(CC) $(WARN) $(TSAN) -DMCP_TLS $(INC) -o $@ server/ocamulti.c $(MULTI) $(MHOSTC) $(CORE) $(OUT)/port-tsan-oc_ws.o $(OUT)/port-tsan-oc_sys.o $(OUT)/tls-tsan.a $(LIBS)
$(OUT)/ocamulti_tsan.sh: $(OUT)/ocamulti_tsan
	printf '#!/bin/sh\nTSAN_OPTIONS=halt_on_error=1 exec setarch $$(uname -m) -R "$$(dirname "$$0")/ocamulti_tsan" "$$@"\n' > $@ && chmod +x $@
$(OUT)/test_oca: $(ROOT)/tests/host/test_oca.c server/oca_core.c $(HDRS) | $(OUT)
	$(CC) $(WARN) $(SAN) -D_DEFAULT_SOURCE -Iserver $(INC) -o $@ $(ROOT)/tests/host/test_oca.c server/oca_core.c $(CORE)

host: $(OUT)/ocabridge $(OUT)/ocabridge_tsan.sh $(OUT)/test_oca $(OUT)/ocamulti $(OUT)/ocamulti_tsan.sh
test: $(OUT)/test_oca
	$(OUT)/test_oca

# The bench needs the pinned engine (OPENCODE), the native test endpoint and the Python venv of
# the aros-mcp root (make -C ../.. build/posix_server build/oc-venv/bin/python).
check: host
	@test -n "$(OPENCODE)" || { echo "set OPENCODE=path/to/opencode (v2.4.5)"; exit 2; }
	$(MAKE) -C $(ROOT) build/posix_server build/oc-venv/bin/python
	cd $(ROOT) && sh tests/opencode/run_bridge.sh "$(OPENCODE)" $(OUT)/ocabridge build/posix_server build/oc-bridge
	cd $(ROOT) && sh tests/opencode/run_bridge.sh "$(OPENCODE)" $(OUT)/ocabridge_tsan.sh build/posix_server build/oc-bridge
# O9: several remote servers at once through oca_multi (OPENCODE: an absolute path).
check-multi: host
	@test -n "$(OPENCODE)" || { echo "set OPENCODE=path/to/opencode (v2.4.5)"; exit 2; }
	$(MAKE) -C $(ROOT) build/posix_server build/oc-venv/bin/python
	cd $(ROOT) && CHECK=multi_check.py sh tests/opencode/run_bridge.sh "$(OPENCODE)" $(OUT)/ocamulti build/posix_server build/oc-multi
	cd $(ROOT) && CHECK=multi_check.py sh tests/opencode/run_bridge.sh "$(OPENCODE)" $(OUT)/ocamulti_tsan.sh build/posix_server build/oc-multi

# ---- AROS x86_64
ACC     = $(AROS_CC) --sysroot=$(AROS_SDK) -I$(AROS_SDK)/include -L$(AROS_SDK)/lib -std=gnu99 -O2 -Wall \
          -Wno-pointer-sign -Wno-volatile-register-var -fno-common -D_XOPEN_SOURCE=600 -D__BSD_VISIBLE=1 \
          -DMCP_BUILD=\"$(AROS_BUILD_ID)\"
# The stamp in mcpattach's $VER: what SDK it was built for (see tools/aros-build-id.sh).
AROS_BUILD_ID ?= $(shell sh $(ROOT)/tools/aros-build-id.sh "$(AROS_CC)" "$(AROS_SDK)" 2>/dev/null)
AINC    = -I$(PORT)/ocore/include -I$(CURLA)/include
# oc_aros_tls.c (the port's): SocketBase for OpenSSL and the pthread keys contrib curl needs, without
# libpthread, as the port links it. oc_aros_crash.c (the port's, since 1.0.0): oc_sys.c's tasks call
# oc_crash_task(), a no-op unless the program installed the crash report (mcpattach does not).
PORTA   = $(PORTW) $(PORT)/ocore/src/oc_aros_tls.c $(PORT)/ocore/src/oc_aros_crash.c
ALIBS   = -L$(CURLA)/lib -L$(CURLA)/lib64 -lcurl -lssl -lcrypto -lz -latomic
aros: $(OUT)/aros-$(AROS_ARCH)/mcpattach
$(OUT)/aros-$(AROS_ARCH)/mcpattach: server/mcpattach.c server/oca_front.c server/oca_caller_lib.c $(BRIDGE) $(HDRS)
	@test -n "$(AROS_CC)" -a -n "$(AROS_SDK)" || { echo "set AROS_CC and AROS_SDK"; exit 2; }
	mkdir -p $(dir $@)
	$(ACC) $(AINC) -o $@ server/mcpattach.c server/oca_front.c server/oca_caller_lib.c $(BRIDGE) $(PORTA) \
	    $(ROOT)/src/net/plat_aros.c $(ROOT)/src/core/mcp_json.c $(ALIBS)

# ---- the port, patched
# patches/*.patch apply to the port's pinned source (deps.sh port) with patch -p1; the port itself
# is never changed in place. The bridge is compiled from this directory, not copied into the port.
port:
	rm -rf $(PPORT) && cp -r $(PORT) $(PPORT)
	for p in patches/*.patch; do [ -e "$$p" ] || continue; patch -d $(PPORT) -p1 --no-backup-if-mismatch < $$p || exit 1; done

# The patched OpenCode app for AROS x86_64, with the file lists of the port's own Makefile
# (LIBOCORE_SRC, GEN_SRC, APP_SRC), built with the cross gcc and the libraries of deps-aros.
POCORE  = oc_rt oc_noise oc_mfs oc_mproc oc_aros_tls oc_aros_crash oc_update oc_store oc_sse oc_net oc_ws oc_sys oc_local ocore
PSRC    = $(POCORE:%=ocore/src/%.c) ocore/gen/oc_types.c ocore/gen/oc_api.c \
          app/aros/opencode.c app/aros/transcript.c app/aros/diffview.c app/aros/cs.c \
          app/oc_app.c app/oc_view.c app/oc_form.c app/oc_diff.c app/oc_rexx.c
PBRIDGE = $(addprefix $(CURDIR)/,server/oca_front.c server/oca_caller_lib.c $(BRIDGE)) $(ROOT)/src/net/plat_aros.c $(ROOT)/src/core/mcp_json.c \
          $(ROOT)/src/app/mcp_watch.c $(ROOT)/src/core/mcp_disc.c $(ROOT)/src/core/mcp_srvlist.c $(ROOT)/src/core/mcp_srvcfg.c \
          $(CURDIR)/server/oca_multi.c $(CURDIR)/server/oca_mfront.c $(ROOT)/src/net/mcp_hub.c $(ROOT)/src/app/mcp_hub_lib.c
port-aros: $(OUT)/aros-x86_64/OpenCode port-catalogs
# The app's catalogs (patch 0005 adds its strings), made by the port's own tools/catcomp.py, which
# checks every translation first: $(OUT)/aros-x86_64/Catalogs/<language>/OpenCode.catalog.
port-catalogs:
	for ct in $(PPORT)/app/aros/catalogs/*.ct; do l=$$(basename $$ct .ct); mkdir -p $(OUT)/aros-x86_64/Catalogs/$$l; \
	  python3 -I $(PPORT)/tools/catcomp.py catalog $(PPORT)/app/aros/catalogs/OpenCode.cd $$ct $(OUT)/aros-x86_64/Catalogs/$$l/OpenCode.catalog || exit 1; done
$(OUT)/aros-x86_64/OpenCode: $(PPORT)/app/aros/opencode.c server/oca_front.c server/oca_caller_lib.c $(BRIDGE) $(HDRS) \
                             $(ROOT)/src/app/mcp_watch.c $(ROOT)/src/core/mcp_disc.c $(ROOT)/src/core/mcp_srvlist.c $(ROOT)/src/core/mcp_srvcfg.c \
                             server/oca_multi.c server/oca_mfront.c $(ROOT)/src/net/mcp_hub.c $(ROOT)/src/app/mcp_hub_lib.c
	@test -n "$(AROS_CC)" -a -n "$(AROS_SDK)" || { echo "set AROS_CC and AROS_SDK"; exit 2; }
	mkdir -p $(dir $@)
	cd $(PPORT) && $(ACC) -Wno-pointer-sign -Wno-format-truncation -Iocore/include -Iocore/gen -Iapp -Iapp/aros -I$(CURDIR)/server -I$(ROOT)/src/app -I$(ROOT)/src/core -I$(CURLA)/include \
	    -DOC_UPDATE_TARGET='"aros-x86_64"' -o $@ $(PSRC) $(PBRIDGE) \
	    -L$(CURLA)/lib -L$(CURLA)/lib64 -lcurl -lssl -ljansson -lcrypto -lz -liffparse -llocale -latomic

clean:
	rm -rf $(OUT) $(PPORT)
