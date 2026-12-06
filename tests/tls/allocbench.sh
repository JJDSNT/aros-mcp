#!/bin/sh
# allocbench.sh OUT MBEDDIR CC [SDK] - builds tests/tls/allocbench.c against a T2 mbedTLS
# (tools/build-mbedtls.sh OUT), with memory_buffer_alloc.c compiled in for variant D.
set -eu
out=$1 m=$2 cc=$3 sdk=${4:-}
here=$(cd "$(dirname "$0")/../.." && pwd)
src=$(readlink -f "$m/src-include")/..
mkdir -p "$out"
printf '#include "mcp_tls_config.h"\n#define MBEDTLS_MEMORY_BUFFER_ALLOC_C\n' > "$out/bench_config.h"
if [ -n "$sdk" ]; then sys="--sysroot=$sdk -I$sdk/include -L$sdk/lib"; else sys="-DMCP_TLS_HOST -lpthread"; fi
$cc $sys -std=gnu99 -O2 -w -I"$out" -I"$m/inc" -I"$m/src-include" -I"$src/library" \
  '-DMBEDTLS_CONFIG_FILE="bench_config.h"' -o "$out/allocbench" \
  "$here/tests/tls/allocbench.c" "$here/src/net/mcp_arena.c" "$src/library/memory_buffer_alloc.c" "$m/libmbedtls-mcp.a" \
  $( [ -z "$sdk" ] && echo -lpthread )
ls -l "$out/allocbench"
