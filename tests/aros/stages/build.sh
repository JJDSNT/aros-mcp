#!/bin/sh
# Builds the staged start-up probes into OUT for one AROS SDK.
#   AROS_CC=... AROS_SDK=... [AROS_ARCH=m68k] sh tests/aros/stages/build.sh OUT
# st_ssl and st_curl link examples/opencode4aros's contrib OpenSSL and libcurl for AROS_ARCH
# (deps.sh aros), with the port's oc_aros_tls.c (SocketBase for OpenSSL's socket BIO) as mcpattach does.
set -eu
OUT=$1; A=${AROS_ARCH:-x86_64}
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../../.." && pwd)
C=$ROOT/build/oc4a/aros-$A; PORT=$ROOT/build/oc4a/port/ocore
mkdir -p "$OUT"
CC="$AROS_CC --sysroot=$AROS_SDK -I$AROS_SDK/include -L$AROS_SDK/lib -O2"
$CC -o "$OUT/st_crt" "$HERE/st.c"
$CC -DST_SSL -DST_NAME='"ssl"' -I"$C/include" -D_XOPEN_SOURCE=600 -D__BSD_VISIBLE=1 -I"$PORT/include" -o "$OUT/st_ssl" "$HERE/st.c" "$PORT/src/oc_aros_tls.c" -L"$C/lib" -L"$C/lib64" -lssl -lcrypto -lz -latomic
$CC -DST_SSL -DST_CURL -DST_NAME='"curl"' -D_XOPEN_SOURCE=600 -D__BSD_VISIBLE=1 -I"$C/include" -I"$PORT/include" \
    -o "$OUT/st_curl" "$HERE/st.c" "$PORT/src/oc_aros_tls.c" -L"$C/lib" -L"$C/lib64" -lcurl -lssl -lcrypto -lz -latomic
$CC -DST_CURL -DST_NAME='"curl0"' -D_XOPEN_SOURCE=600 -D__BSD_VISIBLE=1 -I"$C/include" -I"$PORT/include" \
    -o "$OUT/st_curl0" "$HERE/st.c" "$PORT/src/oc_aros_tls.c" -L"$C/lib" -L"$C/lib64" -lcurl -lssl -lcrypto -lz -latomic
ls -l "$OUT"/st_*
