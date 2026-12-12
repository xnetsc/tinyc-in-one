#!/usr/bin/env python3
"""Drive the deploy-disk peer proof under qemu-system-x86_64.

    drive.py <work> <image> [diskpeer|virtsvc]

The mode names the payload case run_tests.sh built into
the image (diskpeer.c, or virtsvc.c for the round-236
virtualization-surface unit); the checks are the same
shape with the case's own marker prefix.

The machine: qemu q35, 4 vCPUs, 2 GiB of RAM (the peer
plan's partition constants are cut for this machine), the
OVMF firmware in pflash, and the deployment image - built
by run_tests.sh through the deployment interface from the
packaged assets - as a virtio disk.  The image's ESP
carries the packaged stub at the fallback path with
payload.bin (diskpeer.c), svcimg.bin (the packaged peer
service image) and peerplan.bin (its packaged plan)
beside it.

The stub partitions the machine from the plan and starts
the service Linux on CPUs 1..3; the flat payload runs on
CPU 0.  Two consoles, one per operating system: the first
ISA serial port is the flat program's, the service's
console is a virtio console port, each captured on its
own socket.  An e1000 behind user networking gives the
service its network device; no fixture disks and no host
peer process take part - the service's FAT filesystem is
the image's own data partition.

Checks: the stub's partition lines and the payload's
markers on the flat transcript; the service init and
daemon hello (with the FAT capability) and the /fat mount
on the service transcript; the qemu exit code (the
payload's 0, through isa-debug-exit); and, host-side on
the booted image afterwards, the data partition's
DISKPEER.TXT holding the payload's pattern byte for byte
and its HELLO.TXT seed unchanged.

Tool locations come from the environment where the
sandbox layout differs from a stock system: TINYC_QEMU_X86
for the emulator, OVMF_CODE / OVMF_VARS for the firmware
(defaults /usr/share/OVMF/OVMF_CODE_4M.fd and
OVMF_VARS_4M.fd, then the persistent envs copy), MTOOLS_DIR
for the mtools binaries.  A missing tool is a named
failure, never a skip.
"""
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import time

HELLO = b"Hello, flat world!\nSecond line 12345\n"
BOOT_DEADLINE = 1200
DRAIN_TIMEOUT = 10


def pattern(i):
    return (i * 7 + 3) & 0xFF


def find_qemu():
    cands = []
    if os.environ.get("TINYC_QEMU_X86"):
        cands.append(os.environ["TINYC_QEMU_X86"])
    w = shutil.which("qemu-system-x86_64")
    if w:
        cands.append(w)
    cands.append(os.path.expanduser(
        "~/workspace/envs/qemu-sys/bin/qemu-system-x86_64"))
    for c in cands:
        if c and os.access(c, os.X_OK):
            return c
    return None


def find_ovmf():
    code = os.environ.get("OVMF_CODE")
    vars_ = os.environ.get("OVMF_VARS")
    if not (code and vars_):
        for d in ("/usr/share/OVMF", os.path.expanduser(
                "~/workspace/envs/ovmf/usr/share/OVMF")):
            c = os.path.join(d, "OVMF_CODE_4M.fd")
            v = os.path.join(d, "OVMF_VARS_4M.fd")
            if os.path.isfile(c) and os.path.isfile(v):
                code, vars_ = code or c, vars_ or v
                break
    if code and vars_ and os.path.isfile(code) \
            and os.path.isfile(vars_):
        return code, vars_
    return None, None


def find_mtool(name):
    if os.environ.get("MTOOLS_DIR"):
        p = os.path.join(os.environ["MTOOLS_DIR"], name)
        if os.access(p, os.X_OK):
            return p
    w = shutil.which(name)
    if w:
        return w
    for d in ("~/workspace/envs/host-tools/usr/bin",
              "~/workspace/envs/fixtools/bin"):
        p = os.path.expanduser(os.path.join(d, name))
        if os.access(p, os.X_OK):
            return p
    return None


class Run:
    def __init__(self, work, image, mode):
        self.work = work
        self.image = image
        self.mode = mode
        self.prefix = mode.upper()
        self.ser_path = os.path.join(work, f"{mode}.ser")
        self.vc_path = os.path.join(work, f"{mode}.vc")
        self.flat = bytearray()
        self.svc = bytearray()
        self.problems = []
        self.proc = None
        self.ser = None
        self.vcon = None

    def fail(self, msg):
        self.problems.append(msg)

    def qemu_cmd(self, qemu, code, vars_copy):
        w = self.work
        return [
            qemu,
            "-machine", "q35",
            "-cpu", "qemu64", "-smp", "4", "-m", "2048",
            "-drive", "if=pflash,format=raw,readonly=on,"
                      f"file={code},unit=0",
            "-drive", f"if=pflash,format=raw,"
                      f"file={vars_copy},unit=1",
            "-drive", f"file={self.image},format=raw,if=virtio",
            "-chardev",
            f"socket,id=ser0,path={self.ser_path},server=on,wait=on",
            "-serial", "chardev:ser0",
            "-chardev",
            f"socket,id=vc0,path={self.vc_path},server=on,wait=off",
            "-device", "virtio-serial-pci",
            "-device", "virtconsole,chardev=vc0",
            "-vga", "std",
            "-device", "isa-debug-exit,iobase=0x501,iosize=0x2",
            "-display", "none", "-no-reboot",
            "-netdev", "user,id=n0",
            "-device", "e1000,netdev=n0",
        ]

    def pump(self):
        # read each console until it runs dry, not just one
        # recv: a guest that emits a burst and keeps running
        # (or exits - see drain) must not leave bytes queued
        # behind a single buffer's worth of output
        for sock, is_svc in ((self.ser, False),
                             (self.vcon, True)):
            if sock is None:
                continue
            while True:
                try:
                    data = sock.recv(65536)
                except (BlockingIOError, OSError):
                    break
                if not data:
                    break
                if is_svc:
                    self.svc += data
                else:
                    self.flat += data

    def drain(self):
        # qemu has exited (or is killed): read both consoles
        # to EOF before checking anything. The payload
        # prints its last markers and leaves through
        # isa-debug-exit within a single pump interval on a
        # fast host, so whatever it emitted in that final
        # interval is still sitting in the chardev sockets
        # when the poll loop notices the exit; without this
        # drain those bytes are dropped and the checks fail
        # on markers the payload did print (its exit code
        # and the bytes it wrote to the disk prove the run
        # completed). EOF is qemu closing the chardevs; the
        # timeout only bounds a socket that never closes.
        self.connect_vc()
        for sock, is_svc in ((self.ser, False),
                             (self.vcon, True)):
            if sock is None:
                continue
            try:
                sock.settimeout(DRAIN_TIMEOUT)
                while True:
                    data = sock.recv(65536)
                    if not data:
                        break
                    if is_svc:
                        self.svc += data
                    else:
                        self.flat += data
            except OSError:
                pass

    def connect_vc(self):
        if self.vcon is not None:
            return
        try:
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.connect(self.vc_path)
            s.setblocking(False)
            self.vcon = s
        except OSError:
            pass

    def run(self):
        qemu = find_qemu()
        if qemu is None:
            print(f"FAIL {self.mode}: qemu-system-x86_64 not "
                  "found (TINYC_QEMU_X86, PATH, envs/qemu-sys)")
            return 1
        code, vars_ = find_ovmf()
        if code is None:
            print(f"FAIL {self.mode}: OVMF firmware not found "
                  "(OVMF_CODE/OVMF_VARS, /usr/share/OVMF, "
                  "envs/ovmf)")
            return 1
        vars_copy = os.path.join(self.work, "ovmf-vars.fd")
        shutil.copyfile(vars_, vars_copy)
        for p in (self.ser_path, self.vc_path):
            if os.path.exists(p):
                os.unlink(p)
        errlog = open(os.path.join(self.work, "qemu.log"), "wb")
        self.proc = subprocess.Popen(
            self.qemu_cmd(qemu, code, vars_copy),
            stdout=errlog, stderr=errlog)
        deadline = time.time() + 30
        while time.time() < deadline:
            try:
                self.ser = socket.socket(socket.AF_UNIX,
                                         socket.SOCK_STREAM)
                self.ser.connect(self.ser_path)
                break
            except OSError:
                self.ser = None
                if self.proc.poll() is not None:
                    self.fail("qemu exited before serial connect")
                    return self.finish(-1)
                time.sleep(0.1)
        if self.ser is None:
            self.fail("serial socket never appeared")
            return self.finish(-1)
        self.ser.setblocking(False)
        deadline = time.time() + BOOT_DEADLINE
        while self.proc.poll() is None and time.time() < deadline:
            self.connect_vc()
            self.pump()
            # a short interval, not a lazy one: qemu's
            # serial chardev drops guest output it cannot
            # hand to the socket consumer, and the stub's
            # launch burst (peer parts placed .. boot
            # params built) is exactly the stretch a lagging
            # consumer loses - measured gone at a 500 ms
            # cadence, intact at 50 ms; 10 ms keeps the
            # consumer well ahead of that burst
            time.sleep(0.01)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (boot deadline)")
            self.proc.kill()
        rc = self.proc.wait()
        self.drain()
        return self.finish(rc)

    def finish(self, rc):
        flat = bytes(self.flat).replace(b"\r\n", b"\n") \
                               .decode("utf-8", "replace")
        svc = bytes(self.svc).replace(b"\r\n", b"\n") \
                             .decode("utf-8", "replace")
        self.check(flat, svc)
        if rc != 1:
            # isa-debug-exit: qemu exits with (rc << 1) | 1,
            # so the payload's 0 is qemu's 1
            self.fail(f"payload exit code {rc}")
        with open(os.path.join(self.work, f"{self.mode}.serial"),
                  "w") as f:
            f.write(flat)
        with open(os.path.join(self.work,
                               f"{self.mode}.svc-serial"),
                  "w") as f:
            f.write(svc)
        if self.problems:
            for p in self.problems:
                print(f"FAIL {self.mode}: {p}")
            print("---- flat transcript tail ----")
            print(flat[-4000:])
            print("---- service transcript tail ----")
            print(svc[-4000:])
            return 1
        print(f"ok: {self.mode}: run verified")
        return 0

    def check(self, flat, svc):
        p = self.prefix
        if f"{p}-FAIL" in flat:
            m = re.search(rf"{p}-FAIL \d+", flat)
            self.fail(f"payload reported {m.group(0)}")
        needles = ["peer plan found", "peer parts placed",
                   "peer descriptor published",
                   "peer boot params built",
                   f"{p}-BOOT", f"{p}-DESC-OK",
                   f"{p}-SEED-OK", f"{p}-FILE-OK",
                   f"{p}-ALL-OK"]
        if p == "VIRTSVC":
            needles.append("VIRTSVC-VMX-OK")
        for needle in needles:
            if needle not in flat:
                self.fail(f"missing flat marker: {needle}")
        m = re.search(rf"{p}-READY caps=([0-9a-f]+)", flat)
        if not m:
            self.fail("DISKPEER-READY line missing")
        elif not int(m.group(1), 16) & 1:
            self.fail(f"flat caps {m.group(1)} lack the FAT "
                      "capability")
        if "[svc-init] service image init" not in svc:
            self.fail("service init line missing on its console")
        m = re.search(r"\[svcd\] hello posted, caps=([0-9a-f]+)",
                      svc)
        if not m:
            self.fail("service daemon hello missing")
        elif not int(m.group(1), 16) & 1:
            self.fail(f"service caps {m.group(1)} lack the FAT "
                      "capability")
        if "[svcd] mounted /fat" not in svc:
            self.fail("service did not mount /fat")
        self.check_disk()

    def check_disk(self):
        mtype = find_mtool("mtype")
        if mtype is None:
            self.fail("mtype not found (MTOOLS_DIR, PATH, envs)")
            return
        data = open(self.image, "rb").read()
        hdr = data[512:1024]
        if hdr[:8] != b"EFI PART":
            self.fail("booted image lost its GPT")
            return
        elba, = struct.unpack_from("<Q", hdr, 72)
        ecount, esize = struct.unpack_from("<II", hdr, 80)
        parts = []
        entries = data[elba * 512: elba * 512 + ecount * esize]
        for i in range(ecount):
            e = entries[i * esize:(i + 1) * esize]
            if e[:16] == b"\0" * 16:
                continue
            first, last = struct.unpack_from("<QQ", e, 32)
            parts.append((first, last))
        if len(parts) != 2:
            self.fail(f"GPT holds {len(parts)} partitions, "
                      "want 2")
            return
        (d1, d2) = parts[1]
        part = os.path.join(self.work, "data-part.img")
        with open(part, "wb") as f:
            f.write(data[d1 * 512:(d2 + 1) * 512])
        env = dict(os.environ, MTOOLS_SKIP_CHECK="1")

        def read(name):
            r = subprocess.run([mtype, "-i", part, f"::/{name}"],
                               capture_output=True, env=env)
            return r.stdout if r.returncode == 0 else None

        if read(f"{self.prefix}.TXT") != bytes(
                pattern(i) for i in range(3000)):
            self.fail(f"{self.prefix}.TXT content differs on "
                      "disk")
        if read("HELLO.TXT") != HELLO:
            self.fail("HELLO.TXT content changed on disk")


def main():
    work, image = sys.argv[1], sys.argv[2]
    mode = sys.argv[3] if len(sys.argv) > 3 else "diskpeer"
    sys.exit(Run(work, image, mode).run())


if __name__ == "__main__":
    main()
