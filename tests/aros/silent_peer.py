#!/usr/bin/env python3
"""silent_peer.py IP PORT SECONDS - accepts TCP connections and never answers (a bench peer for deadlines)."""
import socket, sys, time
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind((sys.argv[1], int(sys.argv[2]))); s.listen(4); s.settimeout(1)
held, end = [], time.time() + float(sys.argv[3])
while time.time() < end:
    try: held.append(s.accept()[0])
    except socket.timeout: pass
print("accepted", len(held))
