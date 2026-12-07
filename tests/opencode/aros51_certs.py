#!/usr/bin/env python3
"""aros51_certs.py DIR - self-signed P-256 certificates for tests/aros/oc51.script, written into DIR
(the programs' directory, which run_hosted.py copies to C:): front.crt/.key for the host's TLS front
of the engine (192.168.166.1), native.crt/.key for the AROS TLS endpoint (127.0.0.1), wrong.crt
(another authority, trusted by neither side), authn.crt/.key for ocauth.script's endpoint (127.0.0.1 for
the bridge on AROS, 192.168.166.2 for the engine in direct mode) and the native Bearer tokens
ntoken and nwrong (ADR 015). Throwaway lab keys. Valid from two days ago: hosted
AROS keeps local time as its clock, which can be hours behind UTC (needs python3-cryptography)."""
import datetime
import ipaddress
import os
import sys

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import NameOID


def one(d, name, ip, key_out=True, more=()):
    key = ec.generate_private_key(ec.SECP256R1())
    subj = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, ip)])
    now = datetime.datetime.now(datetime.timezone.utc)
    crt = (x509.CertificateBuilder().subject_name(subj).issuer_name(subj).public_key(key.public_key())
           .serial_number(x509.random_serial_number())
           .not_valid_before(now - datetime.timedelta(days=2)).not_valid_after(now + datetime.timedelta(days=3))
           .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address(a)) for a in (ip, *more)]), critical=False)
           .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
           .sign(key, hashes.SHA256()))
    with open(os.path.join(d, name + ".crt"), "wb") as f:
        f.write(crt.public_bytes(serialization.Encoding.PEM))
    if key_out:
        with open(os.path.join(d, name + ".key"), "wb") as f:
            f.write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                      serialization.NoEncryption()))


one(sys.argv[1], "front", "192.168.166.1")
one(sys.argv[1], "native", "127.0.0.1")
one(sys.argv[1], "wrong", "192.168.166.1", key_out=False)
one(sys.argv[1], "authn", "127.0.0.1", more=("192.168.166.2",))
for name in ("ntoken", "nwrong"):
    with open(os.path.join(sys.argv[1], name), "w") as f:
        f.write(name[:4] + "-" + os.urandom(16).hex() + "\n")
