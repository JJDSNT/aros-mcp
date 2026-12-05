#!/usr/bin/env python3
"""Connects and says nothing; the server should close after its read limit (10 s),
whatever happens to the time of day on AROS meanwhile."""
import socket, time, os, sys
t = time.monotonic()
s = socket.create_connection(("192.168.166.2", 8765), 5); s.settimeout(40)
open(os.environ["AROS_OUT"] + "/connected", "w").close()
closed = True
try: b = s.recv(200)
except Exception as e: b = repr(e).encode(); closed = False
print(f"closed after {time.monotonic() - t:.1f} s: {b[:30]}")
sys.exit(0 if closed else 1)        # the server must close; a timeout here is a failure
