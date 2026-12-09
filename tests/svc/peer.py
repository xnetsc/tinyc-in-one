#!/usr/bin/env python3
"""Host peer for the service suite's socket legs.

The service VM sits on qemu's user network; from inside,
the host is 10.0.2.2.  This peer listens there (all
interfaces, on the harness host) as:

  - a TCP echo server on 41001: every byte comes back;
  - a UDP echo server on 41002: every datagram comes back;
  - a minimal DNS server on 41053: any A query is answered
    with 10.0.2.2, so the suite's name resolution is served
    locally and deterministically (the service is configured
    with this resolver through its CONFIG intent).

Runs until killed.
"""
import socket
import struct
import threading

HOST_IP = bytes([10, 0, 2, 2])


def tcp_echo():
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", 41001))
    srv.listen(4)
    while True:
        conn, _ = srv.accept()
        def serve(c=conn):
            try:
                while True:
                    data = c.recv(65536)
                    if not data:
                        break
                    c.sendall(data)
            except OSError:
                pass
            c.close()
        threading.Thread(target=serve, daemon=True).start()


def udp_echo():
    srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    srv.bind(("0.0.0.0", 41002))
    while True:
        data, addr = srv.recvfrom(65536)
        srv.sendto(data, addr)


def dns():
    srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    srv.bind(("0.0.0.0", 41053))
    while True:
        data, addr = srv.recvfrom(4096)
        if len(data) < 12:
            continue
        tid, flags, qd, _, _, _ = struct.unpack(">6H", data[:12])
        if qd != 1:
            continue
        # find the end of the qname
        i = 12
        while i < len(data) and data[i] != 0:
            i += 1 + data[i]
        question = data[12:i + 5]
        answer = (struct.pack(">3H", 0xC00C, 1, 1)
                  + struct.pack(">IH", 60, 4) + HOST_IP)
        resp = (struct.pack(">6H", tid, 0x8180, 1, 1, 0, 0)
                + question + answer)
        srv.sendto(resp, addr)


if __name__ == "__main__":
    for fn in (tcp_echo, udp_echo, dns):
        threading.Thread(target=fn, daemon=True).start()
    threading.Event().wait()
