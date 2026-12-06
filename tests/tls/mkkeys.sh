#!/bin/sh
# mkkeys.sh DIR - throwaway test keys and back-dated certificates, and DIR/testkeys.h
# SAN: the names and addresses (default DNS:arosbox.local,IP:192.168.166.2)
set -eu
d=$1; mkdir -p "$d"; cd "$d"
openssl ecparam -name prime256v1 -genkey -noout -out ec.key
openssl genrsa -out rsa.key 2048 2>/dev/null
cat > ca.cnf <<EOF
[ca]
default_ca=c
[c]
database=db
serial=serial
new_certs_dir=.
default_md=sha256
policy=p
x509_extensions=e
unique_subject=no
[p]
commonName=supplied
[e]
subjectAltName=${SAN:-DNS:arosbox.local,IP:192.168.166.2}
basicConstraints=CA:TRUE
EOF
for k in ec rsa; do
  : > db; echo 01 > serial
  openssl req -new -key $k.key -subj /CN=arosbox.local -out $k.csr
  openssl ca -batch -config ca.cnf -selfsign -keyfile $k.key -in $k.csr -out $k.crt -notext \
    -startdate 20260101000000Z -enddate 20360101000000Z 2>/dev/null
done
for k in ec rsa; do for e in key crt; do
  echo "static const char ${k}_${e}[] ="; sed 's/.*/"&\\n"/' $k.$e; echo ';'
done; done > testkeys.h
