#!/bin/sh
# tlsaccept_host.sh SCHEMA CAFILE - ISSUE-0013 acceptance, the host's side: the TLS endpoint found
# and used as written (discover_accept.py --tls), and the plaintext one, started without PLAIN,
# not announced at all.
set -u
python3 "$(dirname "$0")/discover_accept.py" "$1" --within 120 --tls "$2" || exit 1
if avahi-browse -rptk _agents._tcp | grep -q "AROS\\\\032Plain"; then
  echo "FAIL a plaintext endpoint without PLAIN was announced"; exit 1
fi
echo "PASS the plaintext endpoint without PLAIN was not announced"
