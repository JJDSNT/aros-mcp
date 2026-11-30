#!/bin/sh
# interop.sh KEYDIR - host side (OpenSSL) of interop.script: AROS as TLS server,
# TLS 1.2 and 1.3, then AROS as client of two s_server processes.
k=$1; fails=0
ok() { if [ "$2" = 0 ]; then echo "PASS $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
openssl s_server -accept 192.168.166.1:9443 -cert $k/ec.crt -key $k/ec.key -www -tls1_3 >/dev/null 2>&1 & a=$!
openssl s_server -accept 192.168.166.1:9444 -cert $k/rsa.crt -key $k/rsa.key -www -tls1_2 >/dev/null 2>&1 & b=$!
openssl s_server -accept 192.168.166.1:9445 -cert $k/rsa.crt -key $k/rsa.key -www >/dev/null 2>&1 & c=$!
for t in "8443 ec tls1_3" "8443 ec tls1_2" "8444 rsa tls1_3" "8444 rsa tls1_2"; do set -- $t
  out=$(printf 'GET / HTTP/1.0\r\n\r\n' | timeout 20 openssl s_client -connect 192.168.166.2:$1 -servername arosbox.local -CAfile $k/$2.crt -verify_return_error -verify_hostname arosbox.local -$3 -ign_eof 2>&1)
  echo "$out" | grep -q '^hello' && echo "$out" | grep -q 'Verify return code: 0'; ok "AROS server $2 $3" $?
  [ "${V:-}" ] && echo "$out" | tail -5
done
printf 'x' | timeout 20 openssl s_client -connect 192.168.166.2:8443 -tls1_1 >/dev/null 2>&1; [ $? != 0 ]; ok "AROS server refuses TLS 1.1" $?
while [ ! -f "$AROS_OUT/clients-done" ] && [ $((n=${n:-0}+1)) -lt 40 ]; do sleep 1; done
kill $a $b $c 2>/dev/null
exit $fails
