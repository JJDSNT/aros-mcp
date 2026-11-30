#!/bin/sh
# build-mbedtls.sh OUT CC AR SDK CONFIG SRC PORT - builds the three mbedTLS
# libraries as the AROS tree does (same sources), with CONFIG as configuration.
# SRC: mbedtls-3.6.7; PORT: the AROS workbench/libs/mbedtls directory.
set -eu
out=$1 cc=$2 ar=$3 sdk=$4 config=$5 src=$6 port=$7
rm -rf "$out"; mkdir -p "$out/crypto" "$out/x509" "$out/tls" "$out/inc"
cp "$config" "$out/inc/mbedtls_aros_config.h"
cat > "$out/cc1" <<EOS
#!/bin/sh
exec $cc --sysroot=$sdk -I$sdk/include -I$out/inc -I$src/include -I$src/library -O2 -fno-common -w \\
  '-DMBEDTLS_CONFIG_FILE="mbedtls_aros_config.h"' ${CFLAGS_EXTRA:-} -c "\$1" -o "\$2"
EOS
chmod +x "$out/cc1"
for f in "$src"/library/*.c "$port"/mbedtls_entropy_aros.c "$port"/mbedtls_platform_aros.c; do
  b=$(basename "$f" .c)
  case $b in
    net_sockets) continue ;;
    x509*|pkcs7) d=x509 ;;
    debug|mps_*|ssl_*) d=tls ;;
    *) d=crypto ;;
  esac
  echo "$f $out/$d/$b.o"
done | xargs -P "$(nproc)" -L 1 "$out/cc1"
for d in crypto x509 tls; do $ar rcs "$out/libmbed$d.a" "$out/$d"/*.o; done
ls -l "$out"/*.a
