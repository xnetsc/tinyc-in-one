#!/usr/bin/env python3
"""Drive one service-suite run under qemu-system-aarch64.

    drive.py <stdio|svc> <work> <service-image>

The machine: qemu virt with virtualization on and the
SMMUv3 in stage-2 mode (the passthrough surface's terms),
1 GiB of RAM.  The harness plays the firmware role the svc
stub expects:

  0x40080000  the svc stub (-kernel, enters at EL2)
  0x40100000  the flat payload
  0x47F00000  the bootinfo block this script generates -
              it names the service image beside the payload,
              the way a file-reading entry variant does
  0x78000000  the service image itself

Devices: an e1000 on slot 1 behind user networking (the
host peer is 10.0.2.2), an NVMe on slot 2 carrying the
MBR disk (FAT32 + ext4), an NVMe on slot 3 carrying the
NTFS disk - the devices the framework assigns to the
service VM whole.

stdio mode boots the unmodified round-151 payload with the
service client bound at its testfs seam, types its two
input lines, and checks the battery, the markers and the
exit code from the serial transcript; afterwards it decodes
the FAT partition host-side and compares the bytes the
payload wrote.

svc mode boots tests/svc/svc.c with the host peer running
and checks its phase markers and counters; afterwards it
decodes all three filesystems host-side.
"""
import os
import re
import socket
import struct
import subprocess
import sys
import time

BATTERY = """\
[-42][42][3000000000][deadbeef][ABC][755][A][str][%]
[   42|42   |00042|+42| 42|0xff|010]
[44][4464][-1234567890123][9223372036854775807][18446744073709551615][12345]
[0x1234abcd][(nil)][(null)]
[00042|     042|]
[     hel|hel     |]
[3.250000][3.14][2][4][0]
[0.3333333333][1.234568e+04][1.235e-04]
[1.2345e-05][123456][1.23457e+06][0.10000000000000001]
[100000000000000000000.000000][-0.000000][inf]
[nan][1.500000][3.25]
SN1 n=16 s=0123456
SN2 n=3 s=abc
SN3 n=2 s=V3
VP 7
VF 9
FE 11
"""

HELLO = b"Hello, flat world!\nSecond line 12345\n"
P1_LBA = 2048
P2_LBA = P1_LBA + 65536


def pattern(i):
    return (i * 7 + 3) & 0xFF


def pattern2(i):
    return (i * 3 + 1) & 0xFF


def expected_out():
    body = bytearray(b"OUT 42\n")
    body += bytes(pattern(1000 + i) for i in range(600))
    body[10] = ord('X')
    body[11] = ord('Y')
    body[12] = ord('Z')
    body += b"TAIL\n"
    return bytes(body)


def make_bootinfo(path, payload_size, svcimg_size):
    vals = struct.pack(
        "<4I3Q4I9Q",
        0x42504354, 1, 2, 0,          # magic, version, KERNEL, flags
        0, 0, 0,                      # memmap, count, fb_base
        0, 0, 0, 0,                   # fb w/h/pitch/format
        0,                            # acpi_rsdp
        0x40100000, payload_size,     # image base/size
        0x78000000, svcimg_size,      # service image base/size
        0, 0, 0, 0)                   # reserved
    assert len(vals) == 128
    with open(path, "wb") as f:
        f.write(vals)


def extract(work, lba, name):
    out = os.path.join(work, name)
    subprocess.run(["dd", f"if={work}/fx/disk1.img",
                    f"of={out}", "bs=512", f"skip={lba}",
                    "count=65536", "status=none"], check=True)
    return out


def verify_fat(work, problems):
    fat = extract(work, P1_LBA, "fat-check.img")
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    listing = subprocess.run(["mdir", "-b", "-i", fat, "::/"],
                             capture_output=True, env=env)
    names = set()
    for line in listing.stdout.decode("utf-8", "replace").splitlines():
        line = line.strip()
        if line:
            names.add(line.rsplit("/", 1)[-1])
    want = {"HELLO.TXT", "DATA.BIN", "SUB", "OUT.TXT"}
    if names != want:
        problems.append(f"FAT listing {sorted(names)} != {sorted(want)}")
    def content(name):
        r = subprocess.run(["mtype", "-i", fat, f"::/{name}"],
                           capture_output=True, env=env)
        return r.stdout
    if content("HELLO.TXT") != HELLO:
        problems.append("HELLO.TXT content changed on disk")
    if content("DATA.BIN") != bytes(pattern(i) for i in range(4096)):
        problems.append("DATA.BIN content changed on disk")
    if content("OUT.TXT") != expected_out():
        got = content("OUT.TXT")
        problems.append(f"OUT.TXT on disk: {len(got)} bytes, "
                        f"want {len(expected_out())} (content differs)")


def verify_ext4(work, problems):
    ext4 = extract(work, P2_LBA, "ext4-check.img")
    r = subprocess.run(["debugfs", "-R", "cat /E.TXT", ext4],
                       capture_output=True)
    if r.stdout != bytes(pattern(i) for i in range(3000)):
        problems.append(f"E.TXT on ext4: {len(r.stdout)} bytes, "
                        "content differs from the written pattern")


def verify_ntfs(work, problems):
    r = subprocess.run(["ntfscat", f"{work}/fx/disk2.img", "/N.TXT"],
                       capture_output=True)
    if r.stdout != bytes(pattern2(i) for i in range(1500)):
        problems.append(f"N.TXT on NTFS: {len(r.stdout)} bytes, "
                        "content differs from the written pattern")


class Run:
    def __init__(self, mode, work, svcimg):
        self.mode = mode
        self.work = work
        self.svcimg = svcimg
        self.ser_path = os.path.join(work, f"{mode}.ser")
        self.transcript = bytearray()
        self.problems = []
        self.proc = None
        self.ser = None
        self.peer = None

    def fail(self, msg):
        self.problems.append(msg)

    def qemu_cmd(self, payload):
        w = self.work
        return [
            "qemu-system-aarch64",
            "-machine",
            "virt,gic-version=2,virtualization=on,iommu=smmuv3,"
            "highmem=off",
            "-global", "arm-smmuv3.stage=2",
            "-cpu", "cortex-a57", "-m", "1024",
            "-kernel", f"{w}/svc-stub.bin",
            "-device", f"loader,file={payload},addr=0x40100000",
            "-device", f"loader,file={w}/bootinfo.bin,addr=0x47F00000",
            "-device",
            f"loader,file={self.svcimg},addr=0x78000000",
            "-chardev",
            f"socket,id=ser0,path={self.ser_path},server=on,wait=on",
            "-serial", "chardev:ser0",
            "-display", "none", "-semihosting", "-no-reboot",
            "-netdev", "user,id=n0",
            "-device", "e1000,addr=1,netdev=n0",
            "-drive", f"file={w}/fx/disk1.img,format=raw,if=none,id=d1",
            "-device", "nvme,addr=2,drive=d1,serial=d1",
            "-drive", f"file={w}/fx/disk2.img,format=raw,if=none,id=d2",
            "-device", "nvme,addr=3,drive=d2,serial=d2",
        ]

    def pump(self):
        try:
            data = self.ser.recv(65536)
        except (BlockingIOError, OSError):
            return
        if data:
            self.transcript += data

    def wait_for(self, needle, timeout):
        deadline = time.time() + timeout
        while time.time() < deadline:
            if needle in self.transcript:
                return True
            if self.proc.poll() is not None:
                self.pump()
                return needle in self.transcript
            self.pump()
            time.sleep(0.05)
        return needle in self.transcript

    def run(self):
        w = self.work
        payload = f"{w}/aarch64-{self.mode}.bin"
        make_bootinfo(f"{w}/bootinfo.bin",
                      os.path.getsize(payload),
                      os.path.getsize(self.svcimg))
        if os.path.exists(self.ser_path):
            os.unlink(self.ser_path)
        if self.mode == "svc":
            peer_log = open(f"{w}/peer.log", "wb")
            self.peer = subprocess.Popen(
                [sys.executable,
                 os.path.join(os.path.dirname(
                     os.path.abspath(__file__)), "peer.py")],
                stdout=peer_log, stderr=peer_log)
            time.sleep(0.5)
        errlog = open(f"{w}/{self.mode}.qemu.log", "wb")
        self.proc = subprocess.Popen(self.qemu_cmd(payload),
                                     stdout=errlog, stderr=errlog)
        deadline = time.time() + 20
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
                    return self.finish()
                time.sleep(0.1)
        if self.ser is None:
            self.fail("serial socket never appeared")
            return self.finish()
        self.ser.setblocking(False)

        if self.mode == "stdio":
            self.run_stdio()
        else:
            self.run_svc()
        return self.finish()

    def run_stdio(self):
        if not self.wait_for(b"STDIO-INPUT-READY", 300):
            self.fail("stdio input phase never became ready")
            return
        self.ser.sendall(b"Tinyc 42 3.5\n")
        if not self.wait_for(b"STDIO-INPUT-READY2", 60):
            self.fail("stdio second input wait never reached")
            return
        self.ser.sendall(b"7 8\n")
        # the file phase boots the service on first use; be
        # patient, then wait for qemu to exit by itself
        deadline = time.time() + 1200
        while self.proc.poll() is None and time.time() < deadline:
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (stdio run)")
            self.proc.kill()

    def run_svc(self):
        deadline = time.time() + 1500
        while self.proc.poll() is None and time.time() < deadline:
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (svc run)")
            self.proc.kill()

    def finish(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
        rc = self.proc.wait() if self.proc else -1
        if self.peer:
            self.peer.kill()
        text = bytes(self.transcript).replace(b"\r\n", b"\n") \
                                     .decode("utf-8", "replace")
        if self.mode == "stdio":
            self.check_stdio(text)
        else:
            self.check_svc(text)
        if rc != 0:
            self.fail(f"payload exit code {rc}")
        with open(f"{self.work}/{self.mode}.serial", "w") as f:
            f.write(text)
        if self.problems:
            for p in self.problems:
                print(f"FAIL {self.mode}: {p}")
            print(f"---- transcript tail ({self.mode}) ----")
            print(text[-5000:])
            return 1
        print(f"ok: {self.mode}: run verified")
        return 0

    def check_stdio(self, text):
        if "STDIO-FAIL" in text:
            m = re.search(r"STDIO-FAIL \d+", text)
            self.fail(f"payload reported {m.group(0)}")
        if BATTERY not in text:
            self.fail("printf battery not verbatim in transcript")
        for needle in ("SS 31 8 -77 123 45 abc hi", "SSCANF-OK",
                       "ECHO Tinyc 42 3.5", "SUM 15",
                       "STAT 37 1 1700000000 0",
                       f"HELLO-SUM {sum(HELLO)}",
                       "STDIO-FILES-OK", "STDIO-ALL-OK",
                       "SVC-STARTING-ENOTCONN",
                       "SVC-CLOSED-ENOTCONN", "SVC-READY-OK",
                       "SVC-DROP-ECONNRESET", "SVC-BACK-OK"):
            if needle not in text:
                self.fail(f"missing transcript marker: {needle}")
        dirs = set(re.findall(r"DIR (\S+) (\d+)", text))
        want_dirs = {("HELLO.TXT", "1"), ("DATA.BIN", "1"),
                     ("SUB", "2"), ("OUT.TXT", "1")}
        if dirs != want_dirs:
            self.fail(f"DIR listing {sorted(dirs)} != "
                      f"{sorted(want_dirs)}")
        verify_fat(self.work, self.problems)

    def check_svc(self, text):
        if "SVC-FAIL" in text:
            m = re.search(r"SVC-FAIL \d+", text)
            self.fail(f"payload reported {m.group(0)}")
        for needle in ("SVC-BOOT", "SVC-READY caps=f",
                       "SVC-CLOSED-ENOTCONN", "SVC-REENABLED",
                       "SVC-EXT4-OK", "SVC-NTFS-OK", "SVC-DNS-OK",
                       "SVC-TCP-OK", "SVC-UDP-OK",
                       "SVC-KILL-ECONNRESET",
                       "SVC-RESTARTING-ENOTCONN",
                       "SVC-LIVEHANDLE-ECONNRESET", "SVC-BACK-OK",
                       "SVC-ALL-OK"):
            if needle not in text:
                self.fail(f"missing transcript marker: {needle}")
        m1 = re.search(r"USERVM-OK handler=(\d+) backend=(\d+)",
                       text)
        m2 = re.search(r"USERVM-UNTOUCHED handler=(\d+) "
                       r"backend=(\d+)", text)
        if not m1:
            self.fail("USERVM-OK line missing")
        elif not m2:
            self.fail("USERVM-UNTOUCHED line missing")
        elif m1.groups() != m2.groups():
            self.fail(f"user counters moved: {m1.groups()} -> "
                      f"{m2.groups()}")
        elif int(m1.group(1)) < 2 or int(m1.group(2)) != 0:
            self.fail(f"control counters implausible: {m1.groups()}")
        m = re.search(r"SVC-STATS exits=(\d+) requests=(\d+) "
                      r"restarts=(\d+) doorbells=(\d+)", text)
        if not m:
            self.fail("SVC-STATS line missing")
        else:
            exits, reqs, restarts, bells = (int(g) for g in
                                            m.groups())
            if exits == 0 or reqs == 0:
                self.fail("service counters are zero")
            if restarts < 1:
                self.fail("no service restart recorded")
            if bells == 0:
                self.fail("no doorbells recorded")
        verify_ext4(self.work, self.problems)
        verify_ntfs(self.work, self.problems)
        # the FAT partition still holds the stdio run's writes
        fat_problems = []
        verify_fat(self.work, fat_problems)
        self.problems += [f"post-svc FAT: {p}" for p in fat_problems]


def main():
    mode, work, svcimg = sys.argv[1], sys.argv[2], sys.argv[3]
    sys.exit(Run(mode, work, svcimg).run())


if __name__ == "__main__":
    main()
