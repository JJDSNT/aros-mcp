#!/bin/sh
# build-bench.sh OUTDIR - provider cost benches for AROS; as build-aros.sh.
set -eu
out=$1; mkdir -p "$out"; out=$(realpath "$out"); cd "$(dirname "$0")/.."
cc="$AROS_CC --sysroot=$AROS_SDK -I$AROS_SDK/include -L$AROS_SDK/lib -std=gnu99 -O2 -Wall -Wno-pointer-sign -Wno-volatile-register-var -fno-common ${AROS_CFLAGS:-}"
core="src/core/mcp_json.c src/core/mcp_schema.c src/core/mcp_server.c src/core/mcp_pool.c"
$cc -o "$out/provbench" tests/bench/provbench.c src/net/plat_aros.c $core src/core/mcp_prov.c src/core/mcp_host.c
$cc -DPLAIN -o "$out/plainbench" tests/bench/provbench.c src/net/plat_aros.c $core
$cc -o "$out/httpbench" tests/bench/httpbench.c src/net/plat_aros.c src/net/mcp_call.c src/core/mcp_client.c $core
$cc -o "$out/modbench" tests/bench/modbench.c $core
$cc -nostartfiles -nostdlib -o "$out/modprov" tests/bench/modprov.c
# L6 of ISSUE-0012: the library's client, and the two servers side by side (tests/aros/l6.script)
$cc -o "$out/callbench" tests/bench/callbench.c
