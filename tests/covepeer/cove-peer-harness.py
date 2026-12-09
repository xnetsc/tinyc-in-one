#!/usr/bin/env python3
"""Round 186 acceptance harness (CoVE assistant, peer seat).

Reads the serial wire (a unix socket bound to qemu's serial
port) and asserts the whole assistant round trip:

  Seat evidence (no order among these; the two operating
  systems boot concurrently once the agent has partitioned
  the machine, so their lines interleave freely):
    * the boot agent ran and handed hart 0 to the TSM
    * Salus booted and brought its host VM online
    * the peer service Linux booted on its own harts
    * its /init ran and coved posted its HELLO

  The launch sequence (strictly ordered; the flat payload
  drives it one library call at a time, and the handshake
  order is causal: the payload prints its start before the
  window exists for coved to find, and coved's HELLO is
  what the payload's enable is waiting on):
    start -> service ready -> session created ->
    load-past-end -> session initialized -> guest marker ->
    channel-populated -> destroyed round 0 -> destroyed
    round 1 -> missing image (-ENOENT) -> init underfed
    (E_STATE) with a clean destroy -> bad image (-EINVAL)
    -> PASS

After PASS, the component's own custody accounting is
checked on the whole wire: the last "opens=N closes=M"
line coved printed must have N == M with N > 0 - every
image the component opened across the run was closed
again.

Any "COVEASSIST: FAIL" line fails the run at once.
Everything on the wire is copied to the log file given as
argv[2].  Exit status 0 only if every stage was observed
and the custody check passes.
"""

import re
import socket
import sys
import time

SOCK = sys.argv[1]
LOG = sys.argv[2]
TIMEOUT = float(sys.argv[3]) if len(sys.argv) > 3 else 900.0

SEAT = [
    ("agent", b"AGENT: handing hart 0 to the TSM"),
    ("salus-online", b"Brought online 1 CPU(s)"),
    ("linux-boot", b"Linux version"),
    ("svc-init", b"COVESVC-INIT: service image up"),
    ("coved-ready", b"COVED: ready"),
]

STAGES = [
    ("host-start", b"COVEASSIST: start"),
    ("service-ready", b"COVEASSIST: service ready"),
    ("created", b"COVEASSIST: session created"),
    ("load-past-end", b"COVEASSIST: load-past-end ok"),
    ("initialized", b"COVEASSIST: session initialized"),
    ("guest-marker", b"COVEASSIST: guest marker ok"),
    ("channel-populated", b"COVEASSIST: channel-populated ok"),
    ("destroyed-0", b"COVEASSIST: session destroyed round=0"),
    ("destroyed-1", b"COVEASSIST: session destroyed round=1"),
    ("missing-image", b"COVEASSIST: missing-image ok"),
    ("init-underfed", b"COVEASSIST: init-underfed ok"),
    ("underfed-destroy", b"COVEASSIST: underfed-destroy ok"),
    ("bad-image", b"COVEASSIST: bad-image ok"),
    ("pass", b"COVEASSIST: PASS"),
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
    full = b""
    seat_seen = set()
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
            try:
                probe = conn.recv(4096)
                if not probe:
                    break
            except (socket.timeout, OSError):
                pass
            continue
        log.write(data)
        buf += data
        full += data
        if b"COVEASSIST: FAIL" in buf:
            drain_until = time.time() + 3.0
            while time.time() < drain_until:
                try:
                    more = conn.recv(4096)
                except (socket.timeout, OSError):
                    continue
                if not more:
                    break
                log.write(more)
                full += more
            print("harness: payload reported FAIL", file=sys.stderr)
            return 1
        for name, marker in SEAT:
            if name not in seat_seen and marker in full:
                seat_seen.add(name)
        while stage < len(STAGES) and STAGES[stage][1] in buf:
            if STAGES[stage][0] == "service-ready" \
                    and "coved-ready" not in seat_seen:
                print("harness: service reported ready before "
                      "coved posted HELLO", file=sys.stderr)
                return 1
            buf = buf.split(STAGES[stage][1], 1)[1]
            stage += 1
        if stage >= len(STAGES):
            break
    missing = [name for name, _ in SEAT if name not in seat_seen]
    if missing:
        print("harness: seat evidence missing: %s"
              % ", ".join(missing), file=sys.stderr)
        return 1
    if stage < len(STAGES):
        print("harness: missing stage %s" % STAGES[stage][0],
              file=sys.stderr)
        return 1
    counts = re.findall(rb"opens=(\d+) closes=(\d+)", full)
    if not counts:
        print("harness: no coved custody lines on the wire",
              file=sys.stderr)
        return 1
    opens, closes = (int(counts[-1][0]), int(counts[-1][1]))
    if opens == 0 or opens != closes:
        print("harness: coved custody unbalanced: opens=%d closes=%d"
              % (opens, closes), file=sys.stderr)
        return 1
    print("harness: coved custody balanced: opens=%d closes=%d"
          % (opens, closes))
    return 0


if __name__ == "__main__":
    sys.exit(main())
