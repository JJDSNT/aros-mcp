#!/usr/bin/env python3
"""A TLS front for the OpenCode engine, which serves plain HTTP only: wss:// and https:// on ADDR to
the engine's plain port, for the O5.1 WSS benches (o51_check.py on the host, aros51_check.py for
hosted AROS). Bytes are copied as they are; the WebSocket's framing and masking stay the client's."""
import socket
import ssl
import threading


class TlsFront:
    """A TLS front for the engine: wss:// and https:// on PORT to the engine's plain port. Bytes are
    copied as they are; the WebSocket's framing and masking stay curl's."""

    def __init__(self, addr, crt, key, target=("127.0.0.1", 4096)):
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(crt, key)
        self.target, self.handshakes, self.failed = target, 0, 0
        self.s = socket.create_server(addr)
        self.stop_ = False
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        self.s.settimeout(0.2)
        while not self.stop_:
            try:
                c, _ = self.s.accept()
            except OSError:
                continue
            threading.Thread(target=self.one, args=(c,), daemon=True).start()

    def one(self, c):
        try:
            t = self.ctx.wrap_socket(c, server_side=True)
        except (ssl.SSLError, OSError):
            self.failed += 1
            c.close()
            return
        self.handshakes += 1
        u = socket.create_connection(self.target)

        def pump(a, b):
            try:
                while True:
                    d = a.recv(65536)
                    if not d:
                        break
                    b.sendall(d)
            except OSError:
                pass
            for x in (a, b):
                try:
                    x.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass
        threading.Thread(target=pump, args=(t, u), daemon=True).start()
        pump(u, t)

    def close(self):
        self.stop_ = True
        self.s.close()
