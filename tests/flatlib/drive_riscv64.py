#!/usr/bin/env python3
"""Drive one flatlib run under qemu-system-riscv64.

    drive_riscv64.py <work> <timeout-s>

The machine is the peer suite's (tests/peer/
drive_riscv64.py): the M-mode partitioning stub as the
kernel image (-bios none), the partition plan, the
service image and the payload loaded at their plan
addresses, the service Linux peer-seated beside the flat
payload, the MBR disk and the NTFS disk on NVMe.  The
flat side's serial transcript is written to
<work>/flat-serial.log; the run succeeds iff the payload
prints its FLATLIB DONE line and no FLATLIB FAIL line.
"""
import os
import shutil
import socket
import subprocess
import sys
import time

PLAN_PA = 0x80110000
SVCIMG_PA = 0x99000000
PAYLOAD_PA = 0xA0100000


def qemu_binary():
    env = os.environ.get("TINYC_QEMU_RISCV64")
    if env:
        return env
    shim = os.path.expanduser(
        "~/workspace/envs/qemu-shim-bin/qemu-system-riscv64")
    if os.path.exists(shim):
        return shim
    return shutil.which("qemu-system-riscv64")


def main():
    work, timeout = sys.argv[1], int(sys.argv[2])
    target = sys.argv[3]
    want_self = sys.argv[4] == "1"
    ser_path = os.path.join(work, "ser0.sock")
    vc_path = os.path.join(work, "vc0.sock")
    for p in (ser_path, vc_path):
        if os.path.exists(p):
            os.unlink(p)
    cmd = [
        qemu_binary(),
        "-machine", "virt",
        "-cpu", "rv64", "-smp", "4", "-m", "1024",
        "-bios", "none",
        "-kernel", "%s/stub-riscv64.bin" % work,
        "-device", "loader,file=%s/peerplan-riscv64.bin,"
                   "addr=%#x" % (work, PLAN_PA),
        "-device", "loader,file=%s/service-riscv64-peer.img,"
                   "addr=%#x" % (work, SVCIMG_PA),
        "-device", "loader,file=%s/payload.bin,"
                   "addr=%#x" % (work, PAYLOAD_PA),
        "-chardev", "socket,id=ser0,path=%s,server=on,wait=on"
                    % ser_path,
        "-serial", "chardev:ser0",
        "-chardev", "socket,id=vc0,path=%s,server=on,wait=off"
                    % vc_path,
        "-device", "virtio-serial-pci,addr=4",
        "-device", "virtconsole,chardev=vc0",
        "-display", "none", "-no-reboot",
        "-netdev", "user,id=n0",
        "-device", "e1000,addr=1,netdev=n0",
        "-drive", "file=%s/disk1.img,format=raw,if=none,id=d1"
                  % work,
        "-device", "nvme,addr=2,drive=d1,serial=d1",
        "-drive", "file=%s/disk2.img,format=raw,if=none,id=d2"
                  % work,
        "-device", "nvme,addr=3,drive=d2,serial=d2",
    ]
    errlog = open(os.path.join(work, "qemu.log"), "wb")
    proc = subprocess.Popen(cmd, stdout=errlog, stderr=errlog)
    ser = None
    deadline = time.time() + 60
    while time.time() < deadline:
        try:
            ser = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            ser.connect(ser_path)
            ser.setblocking(False)
            break
        except OSError:
            ser = None
            time.sleep(0.2)
    if ser is None:
        print("FAIL: serial socket never appeared")
        proc.kill()
        return 1

    # the service's own console rides the virtconsole:
    # capture it as evidence (mount and daemon notes land
    # there), best effort - the run is judged on ser0
    vc = None
    try:
        vc = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        vc.connect(vc_path)
        vc.setblocking(False)
    except OSError:
        vc = None
    vclog = open(os.path.join(work, "svc-console-%s.log" % target),
                 "wb")
    flat = bytearray()
    log = open(os.path.join(work, "flat-serial-%s.log" % target), "wb")
    deadline = time.time() + timeout
    done = False
    while time.time() < deadline:
        try:
            data = ser.recv(65536)
            if data:
                flat += data
                log.write(data)
                log.flush()
        except (BlockingIOError, OSError):
            pass
        if vc is not None:
            try:
                vdata = vc.recv(65536)
                if vdata:
                    vclog.write(vdata)
                    vclog.flush()
            except (BlockingIOError, OSError):
                pass
        if b"FLATLIB ONE DONE" in flat or b"FLATLIB ONE FAILURES" in flat:
            done = True
            break
        if proc.poll() is not None:
            break
        time.sleep(0.05)
    if done:
        # the payload's last writes are still settling on
        # the service side when its DONE line lands (the
        # daemon syncs accepted writes to the disk, but the
        # final close-out rides the channel after main
        # returns): give the service a few seconds before
        # the machine is retired, or the last product of a
        # boot can be lost with the still-running daemon
        settle_end = time.time() + 10
        while time.time() < settle_end:
            try:
                data = ser.recv(65536)
                if data:
                    log.write(data)
                    log.flush()
            except (BlockingIOError, OSError):
                pass
            time.sleep(0.05)
    log.close()
    vclog.close()
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()
    text = bytes(flat).decode("utf-8", "replace")
    if not done:
        print("FAIL: payload did not finish within %ds" % timeout)
        print(text[-2000:])
        return 1
    if "FLATLIB FAIL" in text:
        print("FAIL: payload reported failures")
        for ln in text.splitlines():
            if "FLATLIB" in ln:
                print("   ", ln)
        return 1
    want = "FLATLIB COMPILED " + target
    if want not in text:
        print("FAIL: expected line %r" % want)
        return 1
    if want_self and "FLATLIB SELF RUN OK 10420" not in text:
        print("FAIL: self run line missing")
        return 1
    print("flatlib-riscv64: guest run OK (%s compiled%s)"
          % (target, ", self run verified" if want_self else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
