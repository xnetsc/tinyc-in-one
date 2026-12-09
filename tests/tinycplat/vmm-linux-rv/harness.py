#!/usr/bin/env python3
"""Round 166 acceptance harness (riscv64 leg).

Drives the guest console over the unix socket qemu's serial
port is bound to, and asserts the boot chain in order:

  1. the kernel banner ("Linux version 6.6.58")
  2. "Run /init as init process"
  3. the init marker "VMM-GUEST-INIT"
  4. the command leg: send "UNAME\n", expect the reply
     "UNAME Linux 6.6.58 riscv64"; send "ECHO <token>\n",
     expect the token echoed back
  5. the shutdown leg: send "OFF\n", expect the VMM's own
     summary line ("[vmm] run ended") to appear on the same
     wire - proof the guest's SBI shutdown reached the VMM
     and the run loop terminated.

Everything the guest and the VMM print is copied to the log
file given as argv[2].  Exit status 0 only if every stage
was observed; the failing stage is named on stderr.
"""

import socket
import sys
import time

SOCK = sys.argv[1]
LOG = sys.argv[2]
TIMEOUT = 300.0

stages = [
    ("banner", b"Linux version 6.6.58"),
    ("run-init", b"Run /init as init process"),
    ("init-marker", b"VMM-GUEST-INIT"),
]


def main():
    log = open(LOG, "wb", buffering=0)
    buf = b""
    stage = 0
    sent_uname = sent_echo = sent_off = False
    token = b"R166-TOKEN-7f3a"
    deadline = time.time() + TIMEOUT

    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    while True:
        try:
            s.connect(SOCK)
            break
        except OSError:
            if time.time() > deadline:
                print("harness: socket never appeared", file=sys.stderr)
                return 1
            time.sleep(0.1)
    s.settimeout(0.25)

    done_at = None
    while time.time() < deadline:
        try:
            data = s.recv(4096)
            if data:
                log.write(data)
                buf += data
            elif done_at is not None:
                break           # drained: qemu closed the wire
            else:
                break           # the wire closed (qemu exited)
        except socket.timeout:
            pass
        except OSError:
            break
        # after the final stage, keep draining until the wire
        # closes so the VMM's own summary reaches the log
        if done_at is not None:
            if time.time() > done_at + 15:
                break
            continue

        while stage < len(stages) and stages[stage][1] in buf:
            stage += 1
        if stage == len(stages) and not sent_uname:
            s.sendall(b"UNAME\n")
            sent_uname = True
        # the guest's line discipline echoes the input back on
        # the same wire, and the echo can land in the middle of
        # the reply's own writes; match the reply on a copy of
        # the buffer with the echoed input line removed (the
        # same tolerance the ECHO leg below applies).
        clean = buf.replace(b"UNAME\r\n", b"").replace(b"UNAME\n", b"")
        if sent_uname and b"UNAME Linux 6.6.58 riscv64" in clean \
                and not sent_echo:
            s.sendall(b"ECHO " + token + b"\n")
            sent_echo = True
        if sent_echo and token in buf.split(b"ECHO " + token)[-1] \
                and not sent_off:
            s.sendall(b"OFF\n")
            sent_off = True
        if sent_off and b"[vmm] run ended" in buf and done_at is None:
            done_at = time.time()
            print("harness: all stages observed")

    if done_at is not None:
        return 0
    if stage < len(stages):
        print(f"harness: stopped at stage {stages[stage][0]!r}",
              file=sys.stderr)
    elif not sent_echo or token not in buf:
        print("harness: command leg incomplete", file=sys.stderr)
    else:
        print("harness: shutdown leg incomplete", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
