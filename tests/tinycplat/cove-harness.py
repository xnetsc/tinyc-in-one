#!/usr/bin/env python3
"""Round 169 acceptance harness (CoVE / Salus leg).

Reads the serial wire (a unix socket bound to qemu's serial
port) and asserts the CoVE round trip in order:

  1. "COVEHOST: start"          - Salus booted and entered the
                                   host payload it loaded
                                   through the FDT multiboot
                                   module node
  2. "COVEHOST: tsm state=2"    - the TSM answered TsmGetInfo
                                   in the Ready state (in-place
                                   evidence: version and page
                                   geometry ride on the same line)
  3. "COVEHOST: tvm created"     - TvmCreate returned a guest id
  4. "COVEHOST: tvm finalized"   - the measured pages were
                                   accepted and the TVM sealed
  5. "COVEHOST: guest marker ok" - the TVM guest ran and its
                                   CoVE ShareMemory call was
                                   forwarded to the host with the
                                   expected marker payload; the
                                   host accepted the share
  6. "COVEHOST: PASS"            - the guest's SBI reset ended
                                   the run loop and the TVM was
                                   destroyed

Any "COVEHOST: FAIL" line fails the run at once.  Everything
on the wire (OpenSBI banner, Salus log, host prints) is copied
to the log file given as argv[2].  Exit status 0 only if every
stage was observed in order.
"""

import socket
import sys
import time

SOCK = sys.argv[1]
LOG = sys.argv[2]
TIMEOUT = 240.0

STAGES = [
    ("host-start", b"COVEHOST: start"),
    ("tsm-ready", b"COVEHOST: tsm state=2"),
    ("tvm-created", b"COVEHOST: tvm created"),
    ("tvm-finalized", b"COVEHOST: tvm finalized"),
    ("guest-marker", b"COVEHOST: guest marker ok"),
    ("channel-populated", b"COVEHOST: channel-populated ok"),
    ("pass", b"COVEHOST: PASS"),
]


def main():
    log = open(LOG, "wb", buffering=0)
    deadline = time.time() + TIMEOUT
    conn = None
    while conn is None:
        try:
            conn = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            conn.connect(SOCK)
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
            if stage >= len(STAGES):
                break
            # qemu may still be starting; an empty read on a
            # live socket is a timeout, handled above.  A real
            # EOF before all stages is a failure, reported
            # below.
            try:
                probe = conn.recv(4096)
                if not probe:
                    break
            except (socket.timeout, OSError):
                pass
            continue
        log.write(data)
        buf += data
        if b"COVEHOST: FAIL" in buf:
            # Keep draining briefly: the payload prints the
            # failing step and the SBI error code in the same
            # line, in pieces that arrive just after the FAIL
            # prefix.  Returning at once would close the socket
            # and lose them.
            drain_until = time.time() + 3.0
            while time.time() < drain_until:
                try:
                    more = conn.recv(4096)
                except (socket.timeout, OSError):
                    continue
                if not more:
                    break
                log.write(more)
            print("harness: payload reported FAIL", file=sys.stderr)
            return 1
        while stage < len(STAGES) and STAGES[stage][1] in buf:
            buf = buf.split(STAGES[stage][1], 1)[1]
            stage += 1
        if stage >= len(STAGES):
            return 0
    if stage < len(STAGES):
        print("harness: missing stage %s" % STAGES[stage][0],
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
