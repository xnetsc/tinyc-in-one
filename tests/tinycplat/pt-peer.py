#!/usr/bin/env python3
"""Host peer for the pta64 passthrough acceptance.

The guest's e1000 sits on a qemu socket netdev (TCP stream
form: every frame is carried with a 4-byte big-endian length
prefix).  This peer listens for the connection, waits for the
guest's probe frame, verifies it byte for byte, then sends
the reply frame repeatedly for a few seconds (the qemu e1000
model drops receives for a window after each RCTL write, so
one reply is not enough).  Prints PEER-OK once the probe has
been verified and the replies are on the wire.
"""
import socket
import struct
import sys
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 12399
PROBE_TAG = b"PTA64-PROBE"
REPLY_TAG = b"PTA64-REPLY"
PATTERN = bytes(range(32))


def read_exact(conn, n):
    buf = b""
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            return None
        buf += chunk
    return buf


def main():
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", PORT))
    srv.listen(1)
    srv.settimeout(120)
    conn, _ = srv.accept()
    conn.settimeout(120)
    deadline = time.time() + 110
    probe_src = None
    while time.time() < deadline:
        hdr = read_exact(conn, 4)
        if hdr is None:
            break
        (flen,) = struct.unpack(">I", hdr)
        if flen > 65535:
            print("PEER-FAIL: bogus frame length", flen)
            return 2
        frame = read_exact(conn, flen)
        if frame is None:
            break
        if PROBE_TAG in frame:
            if frame[0:6] != b"\xff" * 6:
                print("PEER-FAIL: probe dst is not broadcast")
                return 2
            if frame[12:14] != b"\x88\xb5":
                print("PEER-FAIL: probe ethertype")
                return 2
            if frame[14:25] != PROBE_TAG or frame[25:57] != PATTERN:
                print("PEER-FAIL: probe payload")
                return 2
            probe_src = frame[6:12]
            break
    if probe_src is None:
        print("PEER-FAIL: no probe frame")
        return 2
    reply = probe_src + b"\x02\x00\x00\x00\x00\x01" + b"\x88\xb5" \
        + REPLY_TAG + PATTERN + b"\x00" * 3
    assert len(reply) == 60
    pkt = struct.pack(">I", len(reply)) + reply
    try:
        for _ in range(24):
            conn.sendall(pkt)
            time.sleep(0.25)
    except (BrokenPipeError, ConnectionResetError):
        pass
    print("PEER-OK")
    # drain until the guest side goes away or the deadline hits
    conn.settimeout(30)
    try:
        while True:
            hdr = read_exact(conn, 4)
            if hdr is None:
                break
            (flen,) = struct.unpack(">I", hdr)
            if read_exact(conn, flen) is None:
                break
    except (socket.timeout, ConnectionResetError):
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
