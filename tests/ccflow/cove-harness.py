#!/usr/bin/env python3
"""Round 192 CoVE acceptance harness.

Reads the serial wire (a unix socket bound to qemu's serial
port), copies everything to the log file, and asserts the
markers given on the command line, in order:

    cove-harness.py SOCK LOG TIMEOUT +MARKER ... !MARKER ...

A '+' marker must appear, in the order given; a '!' marker
must never appear; the driver's own "CCFLOWCOVE: FAIL" is
always forbidden.  Exit status 0 only if every required
marker was observed in order and no forbidden one was seen.
"""

import socket
import sys
import time


def main():
    sock_path = sys.argv[1]
    log_path = sys.argv[2]
    timeout = float(sys.argv[3])
    required = []
    forbidden = [b"CCFLOWCOVE: FAIL"]
    for arg in sys.argv[4:]:
        if arg.startswith("+"):
            required.append(arg[1:].encode())
        elif arg.startswith("!"):
            forbidden.append(arg[1:].encode())
        else:
            print("harness: bad marker arg %r" % arg, file=sys.stderr)
            return 2

    log = open(log_path, "wb", buffering=0)
    deadline = time.time() + timeout
    conn = None
    while conn is None:
        try:
            conn = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            conn.connect(sock_path)
        except OSError:
            conn = None
            if time.time() > deadline:
                print("harness: serial socket never appeared",
                      file=sys.stderr)
                return 1
            time.sleep(0.2)
    conn.settimeout(1.0)
    buf = b""
    stage = 0
    while time.time() < deadline:
        try:
            data = conn.recv(4096)
        except socket.timeout:
            data = b""
        except OSError:
            break
        if not data:
            continue
        log.write(data)
        buf += data
        for bad in forbidden:
            if bad in buf:
                print("harness: forbidden marker %r seen" % bad,
                      file=sys.stderr)
                return 1
        while stage < len(required) and required[stage] in buf:
            buf = buf.split(required[stage], 1)[1]
            stage += 1
        if stage >= len(required):
            return 0
    if stage < len(required):
        print("harness: missing stage %r" % required[stage],
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
