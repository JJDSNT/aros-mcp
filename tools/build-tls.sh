#!/bin/sh
# build-tls.sh OUT CC AR SDK - ISSUE-0013: mbedTLS (tools/build-mbedtls.sh) and the linked mcpserver
# with TLS (OUT/mcpserver), plus OUT/mcpserver-measure: fixed entropy, FOR MEASUREMENT ONLY
# (tests/tls/fixed_entropy.c), for a machine without entropy.resource.
set -eu
out=$1 cc=$2 ar=$3 sdk=$4
here=$(cd "$(dirname "$0")/.." && pwd); cd "$here"
mkdir -p "$out"
tools/build-mbedtls.sh "$out/mbed" "$cc" "$ar" "$sdk" >/dev/null
CFLAGS_EXTRA=-DMCP_TLS_MEASURE tools/build-mbedtls.sh "$out/mbed-measure" "$cc" "$ar" "$sdk" >/dev/null
base="$cc --sysroot=$sdk -I$sdk/include -L$sdk/lib -std=gnu99 -O2 -Wall -Wno-pointer-sign -Wno-volatile-register-var -fno-common -DMCP_TLS"
src="src/app/mcpserver.c src/app/mcp_secopt.c src/app/mcp_publish.c src/net/mcp_loop.c src/net/plat_aros.c src/net/mcp_tls.c src/net/mcp_arena.c src/core/*.c"
m=$out/mbed
$base -I$m/inc -I$m/src-include '-DMBEDTLS_CONFIG_FILE="mcp_tls_config.h"' -o "$out/mcpserver" $src $m/libmbedtls-mcp.a
m=$out/mbed-measure
$base -DMCP_TLS_MEASURE -I$m/inc -I$m/src-include '-DMBEDTLS_CONFIG_FILE="mcp_tls_config.h"' -o "$out/mcpserver-measure" tests/tls/fixed_entropy.c $src $m/libmbedtls-mcp.a
# T3: mcptls.library, opened by mcp.library for an endpoint that asks for TLS. No startup code, no C
# library: src/tls/mcptls_crt.c and src/lib/mcplib_crt.c give what mbedTLS needs.
m=$out/mbed
$base -fno-tree-loop-distribute-patterns -nostartfiles -nostdlib -I$m/inc -I$m/src-include '-DMBEDTLS_CONFIG_FILE="mcp_tls_config.h"' \
  -o "$out/mcptls.library" src/tls/mcptls.c src/net/mcp_tls.c src/net/mcp_arena.c src/tls/mcptls_crt.c src/lib/mcplib_crt.c \
  $m/libmbedtls-mcp.a -lgcc
ls -l "$out/mcpserver" "$out/mcpserver-measure" "$out/mcptls.library"
