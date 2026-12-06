"""tls_stub.py - ISSUE-0013 T4: certificates made on the spot (a CA, a server certificate it signed,
one expired, one not valid yet, one for another name, one from another CA) and an OpenSSL TLS
server (Python ssl) answering tools/list, counting the application bytes it received; it can also
stall (accept and never answer) or speak plaintext. For tls_client_check.py and tlscall_host.py."""
import datetime, ipaddress, json, socket, ssl, threading
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import NameOID

now = datetime.datetime.now(datetime.timezone.utc)
day = datetime.timedelta(days=1)
def name(cn): return x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
def write(path, obj):
    with open(path, "wb") as f:
        f.write(obj.public_bytes(serialization.Encoding.PEM) if not hasattr(obj, "private_bytes")
                else obj.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
def make_ca(cn):
    k = ec.generate_private_key(ec.SECP256R1())
    c = (x509.CertificateBuilder().subject_name(name(cn)).issuer_name(name(cn)).public_key(k.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(now - day).not_valid_after(now + 30 * day)
         .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True).sign(k, hashes.SHA256()))
    return k, c
def make_leaf(d, ca, sans, before, after, tag):
    cak, cac = ca
    k = ec.generate_private_key(ec.SECP256R1())
    alt = [x509.DNSName(s) if not s[0].isdigit() else x509.IPAddress(ipaddress.ip_address(s)) for s in sans]
    c = (x509.CertificateBuilder().subject_name(name(sans[0])).issuer_name(cac.subject).public_key(k.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(before).not_valid_after(after)
         .add_extension(x509.SubjectAlternativeName(alt), critical=False).sign(cak, hashes.SHA256()))
    write(f"{d}/{tag}.crt", c); write(f"{d}/{tag}.key", k)
    return f"{d}/{tag}.crt", f"{d}/{tag}.key"

def make_set(d, sans):
    """DIR/ca.crt and the leaves for SANS: returns a dict of (crt, key) by case."""
    ca = make_ca("Test CA"); write(f"{d}/ca.crt", ca[1])
    other = make_ca("Other CA")
    return {"good": make_leaf(d, ca, sans, now - day, now + 10 * day, "good"),
            "expired": make_leaf(d, ca, sans, now - 10 * day, now - day, "expired"),
            "future": make_leaf(d, ca, sans, now + day, now + 10 * day, "future"),
            "wrongname": make_leaf(d, ca, ["elsewhere.example"], now - day, now + 10 * day, "wrongname"),
            "untrusted": make_leaf(d, other, sans, now - day, now + 10 * day, "untrusted")}

class Stub:
    """An OpenSSL TLS server answering tools/list; counts the application bytes it received."""
    def __init__(self, port, crt, key, maxver=None, stall=False, plain=False, addr="127.0.0.1"):
        self.port, self.got, self.handshakes, self.accepted = port, 0, 0, 0
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); self.ctx.load_cert_chain(crt, key)
        if maxver: self.ctx.maximum_version = maxver
        self.stall, self.plain = stall, plain
        self.ls = socket.socket(); self.ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.ls.bind((addr, port)); self.ls.listen(8); self.ls.settimeout(0.2)
        self.stop = False; self.held = []
        threading.Thread(target=self.run, daemon=True).start()
    def run(self):
        while not self.stop:
            try: s, _ = self.ls.accept()
            except OSError: continue
            self.accepted += 1
            if self.stall: self.held.append(s); continue           # accepts, never answers
            threading.Thread(target=self.serve, args=(s,), daemon=True).start()
    def serve(self, s):
        try:
            if self.plain:
                s.settimeout(5); s.recv(4096); s.sendall(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n"); s.close(); return
            s.settimeout(30); t = self.ctx.wrap_socket(s, server_side=True); self.handshakes += 1
            data = b""
            while b"\r\n\r\n" not in data:
                x = t.recv(4096)
                if not x: break
                data += x
            self.got += len(data)
            head, _, body = data.partition(b"\r\n\r\n")
            ln = int([l.split(b":")[1] for l in head.split(b"\r\n") if l.lower().startswith(b"content-length")][0])
            while len(body) < ln: body += t.recv(4096)
            rid = json.loads(body)["id"]
            out = json.dumps({"jsonrpc": "2.0", "id": rid, "result": {"tools": []}}).encode()
            t.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % len(out) + out)
            t.close()
        except Exception:
            try: s.close()
            except OSError: pass
    def close(self):
        self.stop = True; self.ls.close()
        for s in self.held: s.close()
