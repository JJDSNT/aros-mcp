#!/bin/sh
# build-aros.sh OUTDIR - cross-builds the AROS programs.
# AROS_CC: cross compiler; AROS_SDK: the matching .../AROS/Developer.
# Optional:
#   AROS_CFLAGS   added to every compile.
#   AROS_RTLIB    the compiler runtime for the CRT-free modules and mcp.library (default -lgcc;
#                 with clang, for instance, the path of libclang_rt.builtins).
#   AROS_NODNSSD  1: build without dnssd.library's headers (an SDK without dnssd/dnssd.h). The
#                 endpoints are never announced and McpFindRun gives MCPR_NODNSSD, as when
#                 dnssd.library is missing at run time; mcpdiscover and pubtest are not built.
#   AROS_BUILD_ID the stamp in the $VER strings; default from tools/aros-build-id.sh (target/
#                 task layout/library-base convention, read from the SDK: an AROS binary runs
#                 only on a system built from a matching SDK).
set -eu
out=$1; mkdir -p "$out"; out=$(realpath "$out")
cd "$(dirname "$0")/.."
: "${AROS_CC:?}" "${AROS_SDK:?}"
rt=${AROS_RTLIB:--lgcc}
nodnssd=${AROS_NODNSSD:-0}
build=${AROS_BUILD_ID:-$(sh tools/aros-build-id.sh "$AROS_CC" "$AROS_SDK")}
case $build in *[!A-Za-z0-9._/+-]*) echo "AROS_BUILD_ID: letters, digits and ._/+- only" >&2; exit 1 ;; esac
dns=; [ "$nodnssd" = 1 ] && dns=-DMCP_NO_DNSSD
echo "build: $build${dns:+ (no DNS-SD)}"
cc="$AROS_CC --sysroot=$AROS_SDK -I$AROS_SDK/include -L$AROS_SDK/lib -std=gnu99 -O2 -Wall -Wno-pointer-sign -Wno-volatile-register-var -fno-common -DMCP_BUILD=\"$build\" $dns ${AROS_CFLAGS:-}"
# An archive, so that a program gets only the parts it uses: one with plain callbacks gets
# nothing of sessions, accounts and quarantine.
obj=$out/obj; rm -rf "$obj"; mkdir -p "$obj"
for f in src/core/*.c; do $cc -c -o "$obj/$(basename "$f" .c).o" "$f"; done
${AROS_CC%gcc}ar rcs "$obj/libmcp.a" "$obj"/*.o
core=$obj/libmcp.a
$cc -o "$out/mcpserver" src/app/mcpserver.c src/app/mcp_secopt.c src/app/mcp_publish.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/mcpcall" src/app/mcpcall.c src/net/mcp_call.c src/net/plat_aros.c $core
[ "$nodnssd" = 1 ] || $cc -o "$out/mcpdiscover" src/app/mcpdiscover.c
$cc -o "$out/mcpcamd" tests/poc/camd/mcpcamd.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/memhog" tests/aros/memhog.c
$cc -o "$out/starttest" tests/aros/starttest.c src/net/mcp_loop.c $core
[ "$nodnssd" = 1 ] || $cc -o "$out/pubtest" tests/aros/pubtest.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/uptime" tests/aros/uptime.c
$cc -DMCP_STDIO_DOS -o "$out/stdio_peer" tests/host/stdio_peer.c src/transport/mcp_stdio.c src/transport/mcp_dos_pipe.c $core
$cc -o "$out/stdio_pair" tests/aros/stdio_pair.c src/transport/mcp_dos_pipe.c
$cc -o "$out/stdio_pending" tests/aros/stdio_pending.c src/transport/mcp_dos_pipe.c
$cc -o "$out/holdmidi" tests/aros/holdmidi.c
$cc -o "$out/modhost" tests/aros/modhost.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib -o "$out/modasync" tests/aros/modasync.c
$cc -o "$out/provtest" tests/aros/provtest.c src/net/mcp_loop.c src/net/plat_aros.c $core
pv=tests/poc/providers
mod0="$cc -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib"
mod="$cc -DMODULE -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib"
$cc -o "$out/provhost" $pv/provhost.c $pv/camdprov.c $pv/rexxprov.c src/net/mcp_loop.c src/net/plat_aros.c $core
$mod -o "$out/camdprov" $pv/camdprov.c src/core/mcp_json.c $rt
$mod -o "$out/rexxprov" $pv/rexxprov.c src/core/mcp_json.c $rt
# ISSUE-0018: the ARDA client, from its own files only (nothing of MCP)
$cc -o "$out/ardatest" tests/aros/ardatest.c src/arda/arda_client.c src/arda/arda_proto.c
$cc -o "$out/rexxhost" tests/poc/providers/rexxhost.c
$cc -o "$out/sendmidi" tests/poc/providers/sendmidi.c
# Through mcp.library (ISSUE-0012): the library has the core and the loop and no C library;
# lib/ holds the programs that use it, under the same names, for the same scripts.
lib=$out/lib; mkdir -p "$lib"
$mod0 -DMCP_HUB_NATIVE -o "$lib/mcp.library" src/lib/mcplib.c src/lib/mcplib_ep.c src/lib/mcplib_call.c src/lib/mcplib_async.c src/lib/mcplib_hub.c src/lib/mcplib_find.c src/lib/mcplib_life.c src/lib/mcplib_crt.c \
    src/net/mcp_loop.c src/net/mcp_call.c src/net/mcp_hub.c src/core/mcp_client.c \
    src/net/plat_aros.c src/core/mcp_json.c src/core/mcp_schema.c src/core/mcp_server.c src/core/mcp_http.c src/core/mcp_pool.c src/core/mcp_dispatch.c \
    src/core/mcp_prov.c src/core/mcp_host.c -DMCP_PUBLISH_IN_LIBRARY src/app/mcp_publish.c $rt
$cc -DMCP_VIA_LIB -o "$lib/mcpserver" src/app/mcpserver.c src/app/mcp_secopt.c
$cc -o "$lib/eptest" tests/aros/eptest.c src/net/mcp_call.c src/net/plat_aros.c $core
$cc -o "$lib/sesstest" tests/aros/sesstest.c src/net/mcp_call.c src/net/plat_aros.c $core
$cc -o "$lib/libtest" tests/aros/libtest.c
$cc -o "$lib/memloop" tests/aros/memloop.c
$cc -DMCP_VIA_LIB -o "$lib/mcpcall" src/app/mcpcall.c
$cc -o "$lib/calltest" tests/aros/calltest.c
$cc -o "$lib/asynctest" tests/aros/asynctest.c
$cc -o "$lib/hubtest" tests/aros/hubtest.c
# ISSUE-0021 D3: one call kept across runs in a given era
$cc -o "$lib/eracall" tests/aros/eracall.c
# The OpenCode4Aros bridge (mcpattach) links libcurl and the port's oc_ws: it is built by
# examples/opencode4aros/Makefile (make deps-aros aros), not here.
$cc -o "$lib/lifetest" tests/aros/lifetest.c
$cc -o "$lib/findtest" tests/aros/findtest.c
# ISSUE-0018 P1: ARDA's diagnostics as tools, through the library
$cc -o "$lib/ardamcp" src/arda/ardamcp.c src/app/mcp_secopt.c src/arda/arda_client.c src/arda/arda_proto.c
# The trial of ADR 011 through the library: the same providers' sources, sessions by vectors.
$cc -DMCP_VIA_LIB -o "$lib/provhost" $pv/provhost.c $pv/camdprov.c $pv/rexxprov.c
$mod -DMCP_VIA_LIB -o "$lib/camdprov" $pv/camdprov.c $rt
$mod -DMCP_VIA_LIB -o "$lib/rexxprov" $pv/rexxprov.c $rt
cp "$out/rexxhost" "$out/sendmidi" "$lib/"
[ "$nodnssd" = 1 ] || $cc -DMCP_VIA_LIB -o "$lib/mcpdiscover" src/app/mcpdiscover.c src/app/mcp_watch.c src/core/mcp_disc.c
rm -rf "$obj"
ls -l "$out" "$lib"
