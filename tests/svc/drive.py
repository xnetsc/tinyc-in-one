#!/usr/bin/env python3
"""Drive one service-suite run under qemu-system-aarch64.

    drive.py <stdio|svc> <work> <esp-image>

The machine: qemu virt, 4 vCPUs, 1 GiB of RAM, the AAVMF
firmware in pflash.  The ESP carries BOOTAA64.EFI (the
partitioning entry stub), payload.bin, svcimg.bin (the
peer service image) and peerplan.bin (the partition plan).
The stub partitions the machine, starts the service Linux
on CPUs 1..3, and enters the flat payload on CPU 0.

Two consoles, one per operating system, so the transcripts
never contend: the PL011 is the flat program's (its input
lines are typed there in stdio mode), and the service
Linux's console is a virtio console port, captured on its
own socket.  Devices: an e1000 on slot 1 behind user
networking (the host peer is 10.0.2.2), an NVMe on slot 2
carrying the MBR disk (FAT32 + ext4), an NVMe on slot 3
carrying the NTFS disk - the machine's own devices, which
the partition gives to the service Linux whole.

stdio mode boots the unmodified round-151 payload with the
service client bound at its testfs seam, types its two
input lines, and checks the battery, the markers and the
exit code from the flat transcript; afterwards it decodes
the FAT partition host-side and compares the bytes the
payload wrote.

svc mode boots tests/svc/svc.c with the host peer running
and checks its phase markers and counters on the flat
transcript, plus the stub's and the service's own boot
evidence; afterwards it decodes all three filesystems
host-side.
"""
import os
import re
import socket
import subprocess
import sys
import time

DRAIN_TIMEOUT = 10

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
            names.add(line.rstrip("/").rsplit("/", 1)[-1])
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
    def __init__(self, mode, work, esp):
        self.mode = mode
        self.work = work
        self.esp = esp
        self.ser_path = os.path.join(work, f"{mode}.ser")
        self.vc_path = os.path.join(work, f"{mode}.vc")
        self.flat = bytearray()     # the PL011 transcript
        self.svc = bytearray()      # the service console
        self.problems = []
        self.proc = None
        self.ser = None
        self.vcon = None
        self.peer = None

    def fail(self, msg):
        self.problems.append(msg)

    def qemu_cmd(self):
        w = self.work
        return [
            "qemu-system-aarch64",
            # highmem=off pins the PCIe layout to the
            # map the partition plan and the service
            # device tree are written against (ECAM at
            # 0x3F000000, MMIO below 4 GiB); with the
            # default the ECAM moves above 4 GiB and the
            # low window is unclaimed space
            "-machine", "virt,gic-version=2,highmem=off",
            "-cpu", "cortex-a57", "-smp", "4", "-m", "1024",
            "-drive", "if=pflash,format=raw,readonly=on,"
                      f"file={w}/aavmf-code.fd,unit=0",
            "-drive", f"if=pflash,format=raw,"
                      f"file={w}/aavmf-vars.fd,unit=1",
            "-drive", f"file={self.esp},format=raw,if=virtio",
            "-chardev",
            f"socket,id=ser0,path={self.ser_path},server=on,wait=on",
            "-serial", "chardev:ser0",
            "-chardev",
            f"socket,id=vc0,path={self.vc_path},server=on,wait=off",
            "-device", "virtio-serial-pci,addr=4",
            "-device", "virtconsole,chardev=vc0",
            # the operator display: AAVMF's GOP is the
            # ramfb, and the stub hands its framebuffer to
            # the flat side in the bootinfo
            "-device", "ramfb",
            "-display", "none", "-semihosting", "-no-reboot",
            "-netdev", "user,id=n0",
            "-device", "e1000,addr=1,netdev=n0",
            "-drive", f"file={w}/fx/disk1.img,format=raw,if=none,id=d1",
            "-device", "nvme,addr=2,drive=d1,serial=d1",
            "-drive", f"file={w}/fx/disk2.img,format=raw,if=none,id=d2",
            "-device", "nvme,addr=3,drive=d2,serial=d2",
        ]

    def pump(self):
        for sock, buf in ((self.ser, "flat"), (self.vcon, "svc")):
            if sock is None:
                continue
            try:
                data = sock.recv(65536)
            except (BlockingIOError, OSError):
                continue
            if data:
                if buf == "flat":
                    self.flat += data
                else:
                    self.svc += data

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

    def wait_for(self, needle, timeout, svc=False):
        deadline = time.time() + timeout
        while time.time() < deadline:
            if needle in (self.svc if svc else self.flat):
                return True
            if self.proc.poll() is not None:
                self.pump()
                return needle in (self.svc if svc else self.flat)
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        return needle in (self.svc if svc else self.flat)

    def run(self):
        w = self.work
        for p in (self.ser_path, self.vc_path):
            if os.path.exists(p):
                os.unlink(p)
        if self.mode == "svc":
            peer_log = open(f"{w}/peer.log", "wb")
            self.peer = subprocess.Popen(
                [sys.executable,
                 os.path.join(os.path.dirname(
                     os.path.abspath(__file__)), "peer.py")],
                stdout=peer_log, stderr=peer_log)
            time.sleep(0.5)
        errlog = open(f"{w}/{self.mode}.qemu.log", "wb")
        self.proc = subprocess.Popen(self.qemu_cmd(),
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
        if not self.wait_for(b"STDIO-INPUT-READY", 600):
            self.fail("stdio input phase never became ready")
            return
        self.ser.sendall(b"Tinyc 42 3.5\n")
        if not self.wait_for(b"STDIO-INPUT-READY2", 120):
            self.fail("stdio second input wait never reached")
            return
        self.ser.sendall(b"7 8\n")
        # the file phase reaches the service on first use;
        # be patient, then wait for qemu to exit by itself
        deadline = time.time() + 1800
        while self.proc.poll() is None and time.time() < deadline:
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (stdio run)")
            self.proc.kill()

    def run_svc(self):
        deadline = time.time() + 3000
        while self.proc.poll() is None and time.time() < deadline:
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (svc run)")
            self.proc.kill()

    def drain(self):
        # qemu has exited (or is killed): read both consoles
        # to EOF before checking anything.  The wait loops
        # poll the process first and pump second, so whatever
        # the payload emits in the final pump interval before
        # it leaves is still sitting in the chardev sockets
        # when the loop notices the exit; without this drain
        # those bytes are dropped and the checks fail on
        # markers the payload did print.  Measured on this
        # suite (CI run 49060374505, and reproduced locally):
        # both legs ran to completion - exit code 0, the
        # service's restart sequence complete on its console,
        # every host-side disk check exact - while the flat
        # capture ended mid-run (the svc leg at
        # SVC-LIVEHANDLE-ECONNRESET, missing SVC-BACK-OK /
        # SVC-STATS / SVC-ALL-OK; the stdio leg missing its
        # whole file-and-gate tail).  EOF is qemu closing
        # the chardevs; the timeout only bounds a socket
        # that never closes.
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

    def finish(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
        rc = self.proc.wait() if self.proc else -1
        if self.peer:
            self.peer.kill()
        self.drain()
        flat = bytes(self.flat).replace(b"\r\n", b"\n") \
                               .decode("utf-8", "replace")
        svc = bytes(self.svc).replace(b"\r\n", b"\n") \
                             .decode("utf-8", "replace")
        if self.mode == "stdio":
            self.check_stdio(flat, svc)
        else:
            self.check_svc(flat, svc)
        if rc != 0:
            self.fail(f"payload exit code {rc}")
        with open(f"{self.work}/{self.mode}.serial", "w") as f:
            f.write(flat)
        with open(f"{self.work}/{self.mode}.svc-serial", "w") as f:
            f.write(svc)
        if self.problems:
            for p in self.problems:
                print(f"FAIL {self.mode}: {p}")
            print(f"---- flat transcript tail ({self.mode}) ----")
            print(flat[-4000:])
            print(f"---- service transcript tail ({self.mode}) ----")
            print(svc[-4000:])
            return 1
        print(f"ok: {self.mode}: run verified")
        return 0

    def check_stdio(self, flat, svc):
        if "STDIO-FAIL" in flat:
            m = re.search(r"STDIO-FAIL \d+", flat)
            self.fail(f"payload reported {m.group(0)}")
        if BATTERY not in flat:
            self.fail("printf battery not verbatim in transcript")
        for needle in ("SS 31 8 -77 123 45 abc hi", "SSCANF-OK",
                       "ECHO Tinyc 42 3.5", "SUM 15",
                       "STAT 37 1 1700000000 0",
                       f"HELLO-SUM {sum(HELLO)}",
                       "STDIO-FILES-OK", "STDIO-ALL-OK",
                       "SVC-STARTING-ENOTCONN",
                       "SVC-CLOSED-ENOTCONN", "SVC-READY-OK",
                       "SVC-DROP-ECONNRESET", "SVC-BACK-OK"):
            if needle not in flat:
                self.fail(f"missing flat marker: {needle}")
        dirs = set(re.findall(r"DIR (\S+) (\d+)", flat))
        want_dirs = {("HELLO.TXT", "1"), ("DATA.BIN", "1"),
                     ("SUB", "2"), ("OUT.TXT", "1")}
        if dirs != want_dirs:
            self.fail(f"DIR listing {sorted(dirs)} != "
                      f"{sorted(want_dirs)}")
        # the service really booted beside the payload,
        # started by the stub from the plan
        if "[svc-init] service image init" not in svc:
            self.fail("service init line missing on its console")
        if "peer plan found" not in flat:
            self.fail("stub did not report the peer plan")
        verify_fat(self.work, self.problems)

    def check_svc(self, flat, svc):
        if "SVC-FAIL" in flat:
            m = re.search(r"SVC-FAIL \d+", flat)
            self.fail(f"payload reported {m.group(0)}")
        for needle in ("SVC-BOOT", "SVC-READY caps=f",
                       "SVC-CLOSED-ENOTCONN", "SVC-REENABLED",
                       "SVC-CYCLES-OK",
                       "SVC-EXT4-OK", "SVC-NTFS-OK", "SVC-DNS-OK",
                       "SVC-TCP-OK", "SVC-UDP-OK",
                       "SVC-KILL-ECONNRESET",
                       "SVC-RESTARTING-ENOTCONN",
                       "SVC-LIVEHANDLE-ECONNRESET", "SVC-BACK-OK",
                       "SVC-ALL-OK"):
            if needle not in flat:
                self.fail(f"missing flat marker: {needle}")
        # the boot shape itself: the stub partitioned by
        # the plan and the service came up on its own side
        if "peer plan found" not in flat:
            self.fail("stub did not report the peer plan")
        if "[svc-init] service image init" not in svc:
            self.fail("service init line missing on its console")
        m = re.search(r"SVC-STATS exits=(\d+) requests=(\d+) "
                      r"restarts=(\d+) doorbells=(\d+)", flat)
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
    mode, work, esp = sys.argv[1], sys.argv[2], sys.argv[3]
    sys.exit(Run(mode, work, esp).run())


if __name__ == "__main__":
    main()
