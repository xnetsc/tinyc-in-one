#!/usr/bin/env python3
"""Serial feeder for the aarch64 run of the wq payload.

Phase B of tests/tinycplat/wq.c captures a frame out of the
UART receive FIFO in the receive-interrupt handler.  On
x86_64 and riscv64 the UART's own loopback mode supplies the
frame; this qemu's PL011 model (aarch64 virt) does not loop
the transmitter back, so here the frame comes from outside:
qemu's serial port is a pair of named pipes, this script
reads the guest's output, waits for the payload to print
">" (receiver armed), then writes the frame into the pipe.
The bytes arrive through the real receive FIFO and its
interrupt, exactly the path the loopback exercises elsewhere.

Usage: wq_feed.py <stub.bin> <payload.bin> <serial-log>
Exits with the qemu exit code, or 124 on its own timeout.
"""

import os
import subprocess
import sys
import tempfile
import threading
import time

FRAME = b"WQCAPTURE-0123456789-abcdef"
DEADLINE_S = 25.0


def main():
    stub, payload, log_path = sys.argv[1], sys.argv[2], sys.argv[3]
    tmp = tempfile.mkdtemp(prefix="wqfeed-")
    prefix = os.path.join(tmp, "ser")
    os.mkfifo(prefix + ".in")
    os.mkfifo(prefix + ".out")

    received = bytearray()
    lock = threading.Lock()
    log = open(log_path, "wb")

    def reader():
        # Blocks until qemu opens the .out pipe for writing,
        # so no guest output is lost.
        with open(prefix + ".out", "rb", buffering=0) as f:
            while True:
                chunk = f.read(4096)
                if not chunk:
                    break
                with lock:
                    received.extend(chunk)
                log.write(chunk)
                log.flush()

    rt = threading.Thread(target=reader, daemon=True)
    rt.start()

    proc = subprocess.Popen(
        [
            "qemu-system-aarch64",
            "-machine", "virt,gic-version=2",
            "-cpu", "cortex-a57",
            "-m", "128",
            "-kernel", stub,
            "-device", "loader,file=%s,addr=0x40100000" % payload,
            "-serial", "pipe:" + prefix,
            "-display", "none",
            "-semihosting",
            "-no-reboot",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )

    deadline = time.time() + DEADLINE_S
    sent = False
    rc = None
    while time.time() < deadline:
        if not sent:
            with lock:
                armed = b">" in received
            if armed:
                # Blocks until qemu's read end is open (it is,
                # from chardev setup); the frame then sits in
                # the receive FIFO for the payload's handler.
                with open(prefix + ".in", "wb", buffering=0) as f:
                    f.write(FRAME)
                sent = True
        rc = proc.poll()
        if rc is not None:
            break
        time.sleep(0.02)

    if rc is None:
        proc.kill()
        proc.wait()
        log.close()
        return 124
    rt.join(timeout=2)
    log.close()
    return rc


if __name__ == "__main__":
    sys.exit(main())
