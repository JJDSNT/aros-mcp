#!/bin/sh
# build-aros.sh OUTDIR - cross-builds the AROS programs.
# AROS_CC: cross compiler; AROS_SDK: the matching .../AROS/Developer.
set -eu
out=$1; mkdir -p "$out"; out=$(realpath "$out")
cd "$(dirname "$0")/.."
: "${AROS_CC:?}" "${AROS_SDK:?}"
cc="$AROS_CC --sysroot=$AROS_SDK -I$AROS_SDK/include -L$AROS_SDK/lib -std=gnu99 -O2 -Wall -Wno-pointer-sign -Wno-volatile-register-var -fno-common ${AROS_CFLAGS:-}"
core=$(ls src/core/*.c)
$cc -o "$out/mcpserver" src/app/mcpserver.c src/app/mcp_publish.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/mcpcall" src/app/mcpcall.c src/net/mcp_call.c src/net/plat_aros.c $core
$cc -o "$out/mcpdiscover" src/app/mcpdiscover.c
$cc -o "$out/mcpcamd" tests/poc/camd/mcpcamd.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -o "$out/holdmidi" tests/aros/holdmidi.c
$cc -o "$out/modhost" tests/aros/modhost.c src/net/mcp_loop.c src/net/plat_aros.c $core
$cc -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib -o "$out/modasync" tests/aros/modasync.c
$cc -o "$out/provtest" tests/aros/provtest.c src/net/mcp_loop.c src/net/plat_aros.c $core
ls -l "$out"
