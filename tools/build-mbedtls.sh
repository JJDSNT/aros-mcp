#!/bin/sh
# build-mbedtls.sh OUT CC AR [SDK] - mbedTLS for an MCP endpoint (ISSUE-0013): the sources and the
# configuration of the AROS tree, plus src/net/mcp_tls_config.h. Without SDK: for the Linux host
# (host tests). MBEDTLS_SRC and MBEDTLS_PORT may name other places; the defaults are the master build.
set -eu
out=$(realpath -m "$1") cc=$2 ar=$3 sdk=${4:-}
here=$(cd "$(dirname "$0")/.." && pwd)
src=${MBEDTLS_SRC:-$HOME/aros-build-mcpmaster-hosted/bin/linux-x86_64/Ports/mbedtls/mbedtls-3.6.7}
port=${MBEDTLS_PORT:-$HOME/AROS-mcpmaster/workbench/libs/mbedtls}
[ -d "$src/library" ] && [ -f "$port/mbedtls_aros_config.h" ] || { echo "no mbedTLS sources at $src or port at $port" >&2; exit 1; }
rm -rf "$out"; mkdir -p "$out/o" "$out/inc"
cp "$port/mbedtls_aros_config.h" "$here/src/net/mcp_tls_config.h" "$here/src/net/threading_alt.h" "$out/inc/"
if [ -n "$sdk" ]; then flags="--sysroot=$sdk -I$sdk/include"; files="$port/mbedtls_entropy_aros.c $port/mbedtls_platform_aros.c"
else flags="-DMCP_TLS_HOST"; files=; fi
cat > "$out/cc1" <<EOS
#!/bin/sh
exec $cc $flags -I$out/inc -I$src/include -I$src/library -O2 -fno-common -w \\
  '-DMBEDTLS_CONFIG_FILE="mcp_tls_config.h"' ${CFLAGS_EXTRA:-} -c "\$1" -o "\$2"
EOS
chmod +x "$out/cc1"
for f in "$src"/library/*.c $files; do
  b=$(basename "$f" .c)
  [ "$b" = net_sockets ] && continue
  echo "$f $out/o/$b.o"
done | xargs -P "$(nproc)" -L 1 "$out/cc1"
$ar rcs "$out/libmbedtls-mcp.a" "$out"/o/*.o
ln -sfn "$src/include" "$out/src-include"
ls -l "$out/libmbedtls-mcp.a"
