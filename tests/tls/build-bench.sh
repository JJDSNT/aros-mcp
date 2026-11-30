#!/bin/sh
# build-bench.sh OUT CC SDK MBED SRC KEYS PROGRAM.c [CFLAGS] - links a TLS test
# program against a build-mbedtls.sh result.
set -eu
out=$1 cc=$2 sdk=$3 mbed=$4 src=$5 keys=$6 prog=$7; shift 7
$cc --sysroot="$sdk" "$@" -I"$mbed/inc" -I"$keys" '-DMBEDTLS_CONFIG_FILE="mbedtls_aros_config.h"' -I"$src/include" \
  -I"$sdk/include" -L"$sdk/lib" -std=gnu99 -O2 -fno-common -Wall -Wno-volatile-register-var -Wno-pointer-sign -o "$out" "$prog" \
  "$mbed/libmbedtls.a" "$mbed/libmbedx509.a" "$mbed/libmbedcrypto.a"
