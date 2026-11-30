#!/usr/bin/env python3
"""Connects and says nothing; the server should close after its read limit (10 s),
whatever happens to the time of day on AROS meanwhile."""
import socket, time, os
t = time.monotonic()
s = socket.create_connection(("192.168.166.2", 8765), 5); s.settimeout(40)
open(os.environ["AROS_OUT"] + "/connected", "w").close()
try: b = s.recv(200)
except Exception as e: b = repr(e).encode()
print(f"closed after {time.monotonic() - t:.1f} s: {b[:30]}")
