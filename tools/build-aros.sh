#!/bin/sh
# build-aros.sh OUTDIR - cross-builds the AROS programs.
# AROS_CC: cross compiler; AROS_SDK: the matching .../AROS/Developer.
set -eu
out=$1; mkdir -p "$out"; out=$(realpath "$out")
cd "$(dirname "$0")/.."
: "${AROS_CC:?}" "${AROS_SDK:?}"
cc="$AROS_CC --sysroot=$AROS_SDK -I$AROS_SDK/include -L$AROS_SDK/lib -std=gnu99 -O2 -Wall -Wno-pointer-sign -Wno-volatile-register-var -fno-common ${AROS_CFLAGS:-}"
# An archive, so that a program gets only the parts it uses: one with plain callbacks gets
# nothing of sessions, accounts and quarantine.
obj=$out/obj; rm -rf "$obj"; mkdir -p "$obj"
for f in src/core/*.c; do $cc -c -o "$obj/$(basename "$f" .c).o" "$f"; done
${AROS_CC%gcc}ar rcs "$obj/libmcp.a" "$obj"/*.o
core=$obj/libmcp.a
$cc -o "$out/mcpserver" src/app/mcpserver.c src/app/mcp_publish.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/mcpcall" src/app/mcpcall.c src/net/mcp_call.c src/net/plat_aros.c $core
$cc -o "$out/mcpdiscover" src/app/mcpdiscover.c
$cc -o "$out/mcpcamd" tests/poc/camd/mcpcamd.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/memhog" tests/aros/memhog.c
$cc -o "$out/starttest" tests/aros/starttest.c src/net/mcp_loop.c $core
$cc -o "$out/pubtest" tests/aros/pubtest.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/uptime" tests/aros/uptime.c
$cc -o "$out/holdmidi" tests/aros/holdmidi.c
$cc -o "$out/modhost" tests/aros/modhost.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib -o "$out/modasync" tests/aros/modasync.c
$cc -o "$out/provtest" tests/aros/provtest.c src/net/mcp_loop.c src/net/plat_aros.c $core
pv=tests/poc/providers
mod0="$cc -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib"
mod="$cc -DMODULE -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib"
$cc -o "$out/provhost" $pv/provhost.c $pv/camdprov.c $pv/rexxprov.c src/net/mcp_loop.c src/net/plat_aros.c $core
$mod -o "$out/camdprov" $pv/camdprov.c src/core/mcp_json.c -lgcc
$mod -o "$out/rexxprov" $pv/rexxprov.c src/core/mcp_json.c -lgcc
# ISSUE-0018: the ARDA client, from its own files only (nothing of MCP)
$cc -o "$out/ardatest" tests/aros/ardatest.c src/arda/arda_client.c src/arda/arda_proto.c
$cc -o "$out/rexxhost" tests/poc/providers/rexxhost.c
$cc -o "$out/sendmidi" tests/poc/providers/sendmidi.c
# Through mcp.library (ISSUE-0012): the library has the core and the loop and no C library;
# lib/ holds the programs that use it, under the same names, for the same scripts.
lib=$out/lib; mkdir -p "$lib"
$mod0 -o "$lib/mcp.library" src/lib/mcplib.c src/lib/mcplib_ep.c src/lib/mcplib_call.c src/lib/mcplib_find.c src/lib/mcplib_life.c src/lib/mcplib_crt.c \
    src/net/mcp_loop.c src/net/mcp_call.c src/core/mcp_client.c \
    src/net/plat_aros.c src/core/mcp_json.c src/core/mcp_schema.c src/core/mcp_server.c src/core/mcp_http.c src/core/mcp_pool.c \
    src/core/mcp_prov.c src/core/mcp_host.c -DMCP_PUBLISH_IN_LIBRARY src/app/mcp_publish.c -lgcc
$cc -DMCP_VIA_LIB -o "$lib/mcpserver" src/app/mcpserver.c
$cc -o "$lib/eptest" tests/aros/eptest.c src/net/mcp_call.c src/net/plat_aros.c $core
$cc -o "$lib/sesstest" tests/aros/sesstest.c src/net/mcp_call.c src/net/plat_aros.c $core
$cc -o "$lib/libtest" tests/aros/libtest.c
$cc -o "$lib/memloop" tests/aros/memloop.c
$cc -DMCP_VIA_LIB -o "$lib/mcpcall" src/app/mcpcall.c
$cc -o "$lib/calltest" tests/aros/calltest.c
# ISSUE-0021 D3: one call kept across runs in a given era
$cc -o "$lib/eracall" tests/aros/eracall.c
# OpenCode pilot O3: the bridge to an OpenCode engine, Zune window, native calls through the library
oc=examples/opencode
$cc -o "$lib/mcpattach" $oc/mcpattach.c $oc/oca_aros.c $oc/oca_bridge.c $oc/oca_core.c $oc/oca_ws.c src/net/plat_aros.c src/core/mcp_json.c
$cc -o "$lib/lifetest" tests/aros/lifetest.c
$cc -o "$lib/findtest" tests/aros/findtest.c
# ISSUE-0018 P1: ARDA's diagnostics as tools, through the library
$cc -o "$lib/ardamcp" src/arda/ardamcp.c src/arda/arda_client.c src/arda/arda_proto.c
# The trial of ADR 011 through the library: the same providers' sources, sessions by vectors.
$cc -DMCP_VIA_LIB -o "$lib/provhost" $pv/provhost.c $pv/camdprov.c $pv/rexxprov.c
$mod -DMCP_VIA_LIB -o "$lib/camdprov" $pv/camdprov.c -lgcc
$mod -DMCP_VIA_LIB -o "$lib/rexxprov" $pv/rexxprov.c -lgcc
cp "$out/rexxhost" "$out/sendmidi" "$lib/"
$cc -DMCP_VIA_LIB -o "$lib/mcpdiscover" src/app/mcpdiscover.c
rm -rf "$obj"
ls -l "$out" "$lib"
