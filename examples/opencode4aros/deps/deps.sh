#!/bin/sh
# deps.sh - fetch and build what the OpenCode4Aros examples link: libcurl with WebSockets over
# OpenSSL, as the port builds it, and the port's own sources (oc_ws, oc_sys, the Zune app).
#
#   deps.sh fetch                 download into $OC4A_DL and check every digest
#   deps.sh host                  libcurl for the test host (system OpenSSL) into $OC4A_OUT/host
#   deps.sh aros                  OpenSSL and libcurl for AROS into $OC4A_OUT/aros-$AROS_ARCH
#                                 (AROS_CC: the cross gcc; AROS_SDK: the matching .../Developer;
#                                 AROS_ARCH: x86_64, the default, or m68k)
#   deps.sh jansson               jansson for AROS (only the patched port app needs it)
#   deps.sh port                  the port's source tree, unpacked, into $OC4A_OUT/port
#
# Nothing is vendored: every input is pinned by sha256 and fetched from its origin.
#
# - curl 8.21.0 and OpenSSL 4.0.1 are the versions AROS contrib builds.
# - The AROS patches come from aros-development-team/contrib at the commit below. That commit
#   includes curl's per-task bsdsocket base, Curl_aros_SocketBase, which the port's oc_ws uses.
# - curl's configure options are those of the port's own ci/build-deps.sh, with WebSockets on.
#
# Defaults: OC4A_DL=build/oc4a/dl and OC4A_OUT=build/oc4a, both under the aros-mcp root.
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
DL=${OC4A_DL:-$ROOT/build/oc4a/dl}
OUT=${OC4A_OUT:-$ROOT/build/oc4a}
J=${JOBS:-8}
CONTRIB=5783e056d45e3c8ba0409b551c56667098c58b07
RAW=https://raw.githubusercontent.com/aros-development-team/contrib/$CONTRIB

# name  sha256  url
PINS="
curl-8.21.0.tar.xz aa1b66a70eace83dc624508745646c08ae561de512ab403adffb93ac87fc72e6 https://curl.se/download/curl-8.21.0.tar.xz
openssl-4.0.1.tar.gz 2db3f3a0d6ea4b59e1f094ace2c8cd536dffb87cdc39084c5afa1e6f7f37dd09 https://github.com/openssl/openssl/releases/download/openssl-4.0.1/openssl-4.0.1.tar.gz
curl-8.21.0-aros.diff 83db926a6100c38ce91848581f770904f6c35781e78cb90090e46a92a8946938 $RAW/development/libs/curl/curl-8.21.0-aros.diff
openssl-4.0.1-aros.diff 31b1c9f2f654eef4d2b828cb58cd9517ea3936b65ae678d0fa8200d1ab69b578 $RAW/development/libs/openssl/openssl-4.0.1-aros.diff
OpenCode-1.0.0-src.tar.gz 777535d9b4ba205474715a84a657eaa4178ce59003f1eeac3796059ce8e1ede7 https://github.com/Ashahell/Opencode4Aros/releases/download/v1.0.0/OpenCode-1.0.0-src.tar.gz
jansson-2.14.1.tar.gz 2521cd51a9641d7a4e457f7215a4cd5bb176f690bc11715ddeec483e85d9e2b3 https://github.com/akheron/jansson/releases/download/v2.14.1/jansson-2.14.1.tar.gz
"

say() { echo "=== $*"; }

# curl 8.21 has WebSockets unless CURL_DISABLE_WEBSOCKETS; fail rather than build without them.
check_curl() {
    grep -q '^/\* #undef CURL_DISABLE_WEBSOCKETS \*/' lib/curl_config.h || { echo "curl built without WebSockets"; exit 1; }
    grep -q '^#define USE_OPENSSL 1' lib/curl_config.h || { echo "curl built without OpenSSL"; exit 1; }
    grep -E "Protocols:" config.out
}

fetch() {
    mkdir -p "$DL"
    echo "$PINS" | while read -r name sum url; do
        [ -n "$name" ] || continue
        f=$DL/$name
        [ -f "$f" ] || curl -fsSL -o "$f.part" "$url" && { [ ! -f "$f.part" ] || mv "$f.part" "$f"; }
        got=$(sha256sum "$f" | cut -d' ' -f1)
        if [ "$got" != "$sum" ]; then echo "digest mismatch: $name $got (want $sum)"; rm -f "$f"; exit 1; fi
        echo "ok $name"
    done
}

unpack() {   # archive dir
    rm -rf "$2" && mkdir -p "$2"
    case $1 in *.xz) tar -xJf "$1" -C "$2" --strip-components=1 ;; *) tar -xzf "$1" -C "$2" --strip-components=1 ;; esac
}

# The port's ci/build-deps.sh options, the AROS-only ones kept out of the host build.
CURL_COMMON="--disable-shared --enable-static --without-libpsl --disable-ipv6 --disable-socketpair \
 --without-brotli --without-zstd --without-libidn2 --without-nghttp2 \
 --disable-ldap --disable-rtsp --disable-dict --disable-telnet --disable-tftp --disable-pop3 \
 --disable-imap --disable-smtp --disable-gopher --disable-mqtt --disable-smb --disable-docs \
 --disable-manual --enable-websockets --disable-threaded-resolver"

host() {
    P=$OUT/host; W=$OUT/work/host-curl
    say "curl (host)"
    unpack "$DL/curl-8.21.0.tar.xz" "$W"
    cd "$W"
    ./configure --prefix="$P" $CURL_COMMON --with-openssl --without-zlib >config.out 2>&1 || { tail -30 config.log; exit 1; }
    make -j"$J" -C lib >make.out 2>&1 || { grep -m20 error make.out; exit 1; }
    make -C lib install >/dev/null && make -C include install >/dev/null
    check_curl
}

aros() {
    : "${AROS_CC:?}" "${AROS_SDK:?}"
    A=${AROS_ARCH:-x86_64}
    P=$OUT/aros-$A; W=$OUT/work/aros-$A
    CC="$AROS_CC --sysroot=$AROS_SDK"
    CF="-O2 -Wall -fno-stack-protector -fno-strict-aliasing -I$AROS_SDK/include"
    CPPDEFS="-D_XOPEN_SOURCE=600 -D__BSD_VISIBLE=1"
    TOOLS=${AROS_CC%gcc}
    say "openssl (AROS $A)"
    unpack "$DL/openssl-4.0.1.tar.gz" "$W/openssl"
    cd "$W/openssl" && patch -p1 -s <"$DL/openssl-4.0.1-aros.diff"
    env AROS_CC="$CC" AROS_CFLAGS="$CF" AROS_RANLIB="${TOOLS}ranlib" AR="${TOOLS}ar" \
        ./Configure aros-$A-buildsys no-threads no-ssl3 no-asm no-shared no-tests no-apps no-docs \
        --prefix="$P" --openssldir=/ENVARC/SSL >config.out 2>&1 || { tail -30 config.out; exit 1; }
    make -j"$J" build_libs >make.out 2>&1 || { grep -m20 -E "error|Error" make.out; tail -20 make.out; exit 1; }
    make install_dev >/dev/null
    say "curl (AROS $A)"
    unpack "$DL/curl-8.21.0.tar.xz" "$W/curl"
    cd "$W/curl" && patch -p1 -s <"$DL/curl-8.21.0-aros.diff"
    # As the port: AROSTCP refuses SO_NOSIGPIPE, and bsdsocket has no SIGPIPE.
    sed -i 's|^#ifdef SO_NOSIGPIPE$|#if defined(SO_NOSIGPIPE) \&\& !defined(__AROS__)|' lib/curl_setup.h
    grep -q "SO_NOSIGPIPE) && !defined(__AROS__)" lib/curl_setup.h
    L=$P/lib; [ -d "$P/lib64" ] && L="$P/lib64 -L$P/lib"
    CC="$CC" CFLAGS="$CF" CPPFLAGS="$CPPDEFS -I$P/include" LDFLAGS="-L$L -L$AROS_SDK/lib" AR="${TOOLS}ar" RANLIB="${TOOLS}ranlib" \
    LIBS="-lmiami -lnet" ./configure --host=$A-aros --prefix="$P" $CURL_COMMON --with-openssl="$P" \
        --disable-threadsafe >config.out 2>&1 || { tail -40 config.log; exit 1; }
    make -j"$J" -C lib >make.out 2>&1 || { grep -m20 error make.out; exit 1; }
    make -C lib install >/dev/null && make -C include install >/dev/null
    check_curl
}

jansson() {
    : "${AROS_CC:?}" "${AROS_SDK:?}"
    P=$OUT/aros-x86_64; W=$OUT/work/aros/jansson
    say "jansson (AROS x86_64)"
    unpack "$DL/jansson-2.14.1.tar.gz" "$W"
    cd "$W"
    CC="$AROS_CC --sysroot=$AROS_SDK" CFLAGS="-O2 -Wall -I$AROS_SDK/include -D_XOPEN_SOURCE=600 -D__BSD_VISIBLE=1" \
        ./configure --host=x86_64-aros --prefix="$P" --disable-shared --enable-static >config.out 2>&1 || { tail -30 config.log; exit 1; }
    make -j"$J" -C src >make.out 2>&1 || { tail -30 make.out; exit 1; }
    make -C src install >/dev/null
}

port() {
    say "OpenCode4Aros 1.0.0 source"
    unpack "$DL/OpenCode-1.0.0-src.tar.gz" "$OUT/port"
}

for t in "$@"; do "$t"; done
