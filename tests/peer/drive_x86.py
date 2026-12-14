#!/usr/bin/env python3
"""Drive one peer-suite run under qemu-system-x86_64.

    drive_x86.py <stdio|peer> <work> <esp-image>

The x86_64 twin of drive.py, the same checks against the
same payloads.  The machine: qemu q35, 4 vCPUs, 2 GiB of
RAM, the OVMF firmware in pflash.  The ESP carries
BOOTX64.EFI (the partitioning entry stub), payload.bin,
svcimg.bin (the peer service image) and peerplan.bin (the
partition plan).  The stub partitions the machine, starts
the service Linux on CPUs 1..3, and enters the flat
payload on CPU 0.

Two consoles, one per operating system, so the transcripts
never contend: the first ISA serial port is the flat
program's (its input lines are typed there in stdio
mode), and the service Linux's console is a virtio console
port, captured on its own socket.  Devices: an e1000
behind user networking (the host peer is 10.0.2.2), an
NVMe carrying the MBR disk (FAT32 + ext4), an NVMe
carrying the NTFS disk - the machine's own devices, which
the partition gives to the service Linux whole.  The
payload's exit goes through the isa-debug-exit device, so
a payload return code of 0 is a qemu exit code of 1.

stdio mode boots the unmodified round-151 payload bound to
the peer channel backend and checks the battery, the gate
markers and the FAT contents host-side, exactly as the
nested suite does.  peer mode boots tests/peer/peer.c and
checks both transcripts: the flat side's phase markers and
the service side's own log, including its second boot
after the self-restart.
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


def extract(work, lba, name):
    out = os.path.join(work, name)
    subprocess.run(["dd", f"if={work}/fx/disk1.img",
                    f"of={out}", "bs=512", f"skip={lba}",
                    "count=65536", "status=none"], check=True)
    return out


def fat_content(work, name):
    fat = extract(work, P1_LBA, "fat-check.img")
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    r = subprocess.run(["mtype", "-i", fat, f"::/{name}"],
                       capture_output=True, env=env)
    return r.stdout


def verify_fat_stdio(work, problems):
    fat = extract(work, P1_LBA, "fat-check.img")
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    listing = subprocess.run(["mdir", "-b", "-i", fat, "::/"],
                             capture_output=True, env=env)
    names = set()
    for line in listing.stdout.decode("utf-8", "replace").splitlines():
        line = line.strip()
        if line:
            # mdir spells a directory entry with a trailing
            # slash ("::/SUB/"); strip it before taking the
            # last component (the sibling drives' shape)
            name = line.rstrip("/").rsplit("/", 1)[-1]
            if name:
                names.add(name)
    want = {"HELLO.TXT", "DATA.BIN", "SUB", "OUT.TXT"}
    if names != want:
        problems.append(f"FAT listing {sorted(names)} != {sorted(want)}")
    if fat_content(work, "HELLO.TXT") != HELLO:
        problems.append("HELLO.TXT content changed on disk")
    if fat_content(work, "DATA.BIN") != bytes(pattern(i) for i in range(4096)):
        problems.append("DATA.BIN content changed on disk")
    if fat_content(work, "OUT.TXT") != expected_out():
        problems.append("OUT.TXT content differs on disk")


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
            "qemu-system-x86_64",
            "-machine", "q35",
            "-cpu", "qemu64", "-smp", "4", "-m", "2048",
            "-drive", "if=pflash,format=raw,readonly=on,"
                      "file=/usr/share/OVMF/OVMF_CODE_4M.fd,unit=0",
            "-drive", f"if=pflash,format=raw,"
                      f"file={w}/ovmf-vars.fd,unit=1",
            "-drive", f"file={self.esp},format=raw,if=virtio",
            "-chardev",
            f"socket,id=ser0,path={self.ser_path},server=on,wait=on",
            "-serial", "chardev:ser0",
            "-chardev",
            f"socket,id=vc0,path={self.vc_path},server=on,wait=off",
            "-device", "virtio-serial-pci",
            "-device", "virtconsole,chardev=vc0",
            # the operator display: OVMF's GOP is the
            # standard VGA, and the stub hands its
            # framebuffer to the flat side in the bootinfo
            "-vga", "std",
            "-device", "isa-debug-exit,iobase=0x501,iosize=0x2",
            "-display", "none", "-no-reboot",
            "-netdev", "user,id=n0",
            "-device", "e1000,netdev=n0",
            "-drive", f"file={w}/fx/disk1.img,format=raw,if=none,id=d1",
            "-device", "nvme,drive=d1,serial=d1",
            "-drive", f"file={w}/fx/disk2.img,format=raw,if=none,id=d2",
            "-device", "nvme,drive=d2,serial=d2",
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
        buf = self.svc if svc else self.flat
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
        if self.mode == "peer":
            peer_log = open(f"{w}/peer-host.log", "wb")
            self.peer = subprocess.Popen(
                [sys.executable,
                 os.path.join(os.path.dirname(
                     os.path.abspath(__file__)),
                     "..", "svc", "peer.py")],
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
            self.run_peer()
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
        deadline = time.time() + 1800
        while self.proc.poll() is None and time.time() < deadline:
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (stdio run)")
            self.proc.kill()

    def run_peer(self):
        deadline = time.time() + 3000
        while self.proc.poll() is None and time.time() < deadline:
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (peer run)")
            self.proc.kill()

    def finish(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
        rc = self.proc.wait() if self.proc else -1
        if self.peer:
            self.peer.kill()
        # drain: the payload's last lines and its exit can
        # land inside one pump interval, and whatever is
        # still sitting in the console sockets at exit
        # would otherwise never be read - the verdict would
        # be computed on a truncated transcript (the same
        # defect rounds 235/240/245 fixed in the sibling
        # drives).  Pump until a full pass adds nothing,
        # bounded so a wedged socket cannot hang the verdict.
        drain_deadline = time.time() + 5
        while time.time() < drain_deadline:
            before = len(self.flat) + len(self.svc)
            self.connect_vc()
            self.pump()
            if len(self.flat) + len(self.svc) == before:
                break
            time.sleep(0.05)
        flat = bytes(self.flat).replace(b"\r\n", b"\n") \
                               .decode("utf-8", "replace")
        svc = bytes(self.svc).replace(b"\r\n", b"\n") \
                             .decode("utf-8", "replace")
        if self.mode == "stdio":
            self.check_stdio(flat, svc)
        else:
            self.check_peer(flat, svc)
        if rc != 1:
            # isa-debug-exit: qemu exits with (rc << 1) | 1,
            # so the payload's 0 is qemu's 1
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
        # on the success path, echo the flat side's
        # segment markers ahead of the verdict: the
        # failure path dumps the transcript tails, but
        # a passing run otherwise leaves only this
        # harness's own lines in the log, and the
        # segment verdicts cannot be checked against
        # the payload's original lines from a CI log
        # (round 254: run 49129500600 passed aarch64
        # with zero PEER-CCA-* lines in the job log)
        for line in flat.splitlines():
            if line.startswith(("PEER-", "PEER1-")):
                print(line)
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
        # the service really booted beside the payload
        if "[svc-init] service image init" not in svc:
            self.fail("service init line missing on its console")
        if "peer plan found" not in flat:
            self.fail("stub did not report the peer plan")
        verify_fat_stdio(self.work, self.problems)

    def check_peer(self, flat, svc):
        if "PEER-FAIL" in flat:
            m = re.search(r"PEER-FAIL \d+", flat)
            self.fail(f"payload reported {m.group(0)}")
        for needle in ("PEER-BOOT", "PEER-DESC-OK",
                       "PEER-READY caps=f", "PEER-FILE-OK",
                       "PEER-NET-OK", "PEER-RSRC-DEFAULT-OK",
                       "PEER-RSRC-CALLBACK-OK",
                       "PEER-RSRC-REJECT-OK", "PEER-CPU-OK",
                       "PEER-MEM-FLAT-OK", "PEER-MEM-OK",
                       "PEER-KILL-ECONNRESET",
                       "PEER-RESTARTING-ENOTCONN",
                       "PEER-LIVEHANDLE-ECONNRESET",
                       "PEER-BACK-OK", "PEER-KEXEC-RESTARTING",
                       "PEER-KEXEC-ENOTCONN",
                       "PEER-KEXEC-BACK-OK", "PEER-NOVM-OK",
                       "PEER-ALL-OK"):
            if needle not in flat:
                self.fail(f"missing flat marker: {needle}")
        # DNS / UDP legs: the harness side of both rides
        # host UDP sockets.  Where the sandbox forbids
        # host UDP outright (round 160 finding), the
        # payload reports SKIP and the leg is UNVERIFIED
        # here, not failed; either way one of the two
        # markers must be present.
        for leg in ("DNS", "UDP"):
            if f"PEER-{leg}-OK" not in flat and \
                    f"PEER-{leg}-SKIP" not in flat:
                self.fail(f"missing flat marker: PEER-{leg}-*")
            elif f"PEER-{leg}-SKIP" in flat:
                print(f"note: PEER-{leg} UNVERIFIED in this "
                      "sandbox (host UDP forbidden)")
        m = re.search(r"PEER-CPU-SVC work (\d+) -> (\d+)", flat)
        if not m or not int(m.group(2)) > int(m.group(1)):
            self.fail("service CPU work counter did not climb")
        m = re.search(r"PEER-CPU-FLAT work (\d+) -> (\d+)", flat)
        if not m or not int(m.group(2)) > int(m.group(1)):
            self.fail("flat CPU work counter did not climb")
        m2 = re.search(r"PEER-CPU-BACK work (\d+) \(was (\d+)\)",
                       flat)
        if not m2 or not int(m2.group(1)) > int(m2.group(2)):
            self.fail("service CPU work did not resume higher")
        m = re.search(r"PEER-MEM-SVC bytes=(\d+) first=(\d+)",
                      flat)
        if not m or int(m.group(1)) != 33554432:
            self.fail("service arena size wrong or missing")
        m = re.search(r"PEER-STATS bells_in=(\d+) requests=(\d+) "
                      r"restarts=(\d+) bells_out=(\d+)", flat)
        if not m:
            self.fail("PEER-STATS line missing")
        else:
            bells_in, reqs, restarts, bells_out = (
                int(g) for g in m.groups())
            if reqs == 0 or bells_out == 0:
                self.fail("channel counters are zero")
            if bells_in == 0:
                self.fail("no doorbells arrived from the service")
            if restarts < 2:
                self.fail(f"restarts {restarts} < 2 "
                          "(daemon kill + kernel self-restart)")
        # the service side's own evidence
        # the second boot is proven by the kernel's own
        # per-boot line that this console channel actually
        # carries.  The version banner itself is printed
        # before the virtio console port exists, and the
        # host drops what the guest writes to a port that
        # is not ready yet, so the banner never reaches
        # this transcript in either boot (measured across
        # every run of the round-182 closeout: banner
        # count 0 while the second boot's later kernel
        # lines, its init and its worker all arrive).
        # "Run /init as init process" is printed by the
        # kernel once per boot, late enough to be carried.
        if svc.count("Run /init as init process") < 2:
            self.fail("service kernel did not boot twice "
                      "(initial + self-restart)")
        if svc.count("[svc-init] service image init") < 2:
            self.fail("service init did not run twice")
        if svc.count("[svcwork] resource worker ready") < 2:
            self.fail("resource worker did not come up twice")
        for needle in ("[svcwork] migratable CPU onlined",
                       "[svcwork] migratable CPU offlined",
                       "[svcwork] arena claimed and patterned",
                       "[svcwork] arena verified and released",
                       "[svcwork] restart requested"):
            if needle not in svc:
                self.fail(f"missing service marker: {needle}")
        # resource requests: the service asked for the
        # operator console over the ledger queue and got a
        # definite answer every time - the default handler
        # forwarded the first, the registered callback
        # forwarded the second (both therefore appear on
        # the flat side's console), and the third was
        # refused with the named verdict and never printed
        for needle in ("[svcwork] rsrc default: status=1",
                       "[svcwork] rsrc callback: status=1",
                       "[svcwork] rsrc reject: status=-400"):
            if needle not in svc:
                self.fail(f"missing service marker: {needle}")
        for needle in ("SVC-LOG-DEFAULT-MARKER",
                       "SVC-LOG-CALLBACK-MARKER"):
            if needle not in flat:
                self.fail(f"forwarded service log line missing "
                          f"on the flat console: {needle}")
        if "SVC-LOG-REJECT-MARKER" in flat:
            self.fail("a refused resource request reached "
                      "the flat console")
        # the files the payload wrote, decoded host-side
        if fat_content(self.work, "PEER.TXT") != bytes(
                pattern(i) for i in range(2000)):
            self.fail("PEER.TXT content differs on disk")
        if fat_content(self.work, "HELLO.TXT") != HELLO:
            self.fail("HELLO.TXT content changed on disk")


def main():
    mode, work, esp = sys.argv[1], sys.argv[2], sys.argv[3]
    if mode == "snap":
        sys.exit(run_snap_suite(work))
    sys.exit(Run(mode, work, esp).run())


# ------------------------------------------------------------------
# the snapshot suite: six boots over one reserved-area disk.
# The x86_64 twin of tests/svc/drive.py's snap suite - the
# same payloads (tests/svc/snap.c, snapdef.c), the same six
# boots, the same markers; the machine is this file's q35
# and the payload's exit comes through the isa-debug-exit
# device, so a payload return code of 0 is a qemu exit
# code of 1.
# ------------------------------------------------------------------

RESV_LBA = 2048


def make_resv_disk(path, mib=384):
    """A disk whose only partition is swap-typed (MBR 0x82):
    the shape the service's snapshot reserved area is found
    by.  Zeroed otherwise - in particular, no snapshot
    header."""
    with open(path, "wb") as f:
        f.truncate(mib * 1024 * 1024)
    total = mib * 1024 * 1024 // 512
    entry = bytearray(16)
    entry[4] = 0x82
    entry[5] = 0xFE
    entry[6] = 0xFF
    entry[7] = 0xFF
    struct.pack_into("<I", entry, 8, RESV_LBA)
    struct.pack_into("<I", entry, 12, total - RESV_LBA)
    with open(path, "r+b") as f:
        f.seek(446)
        f.write(entry)
        f.seek(510)
        f.write(b"\x55\xaa")


def flip_byte(path, off):
    with open(path, "r+b") as f:
        f.seek(off)
        b = f.read(1)
        f.seek(off)
        f.write(bytes([b[0] ^ 0xFF]))


class SnapRun(Run):
    """One snapshot-suite boot: the peer machine plus the
    reserved-area disk on a third NVMe."""

    def __init__(self, work, esp, disk3, tag):
        super().__init__("snap" + tag, work, esp)
        self.disk3 = disk3
        self.tag = tag

    def qemu_cmd(self):
        cmd = super().qemu_cmd()
        cmd += ["-drive",
                f"file={self.disk3},format=raw,if=none,id=d3",
                "-device", "nvme,drive=d3,serial=d3"]
        return cmd

    def run(self):
        w = self.work
        for p in (self.ser_path, self.vc_path):
            if os.path.exists(p):
                os.unlink(p)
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
        deadline = time.time() + 3000
        self.terminal_break = False
        terminal_at = None
        while self.proc.poll() is None and time.time() < deadline:
            self.connect_vc()
            self.pump()
            # The payload's terminal markers are its
            # verdict, and the boot is not over at the
            # marker: the payload returns, the stub exits
            # the machine through the isa-debug-exit
            # device, and this loop waits for that exit -
            # it is part of what the suite certifies (the
            # aarch64 seat's drive carries the same rule;
            # round 248 moved the trampoline's saved frame
            # onto the stub's own stack, so the return out
            # of a restored service is a certified path,
            # and a payload that prints its marker and
            # never exits fails below).
            if terminal_at is None:
                hit = b"SNAP-FAIL" in self.flat or any(
                    m in self.flat for m in
                    (b"SNAP-ALL-OK", b"SNAP-HDRTAMPER-OK",
                     b"SNAP-HASHTAMPER-OK", b"SNAP-XIMAGE-OK",
                     b"SNAP-DEFAULT-OK"))
                # boot D's payload ends at its restore
                # marker (in boot A the same marker is
                # mid-flow and must not end the run)
                if self.tag == "D" \
                        and b"SNAP-RESTORE-OK" in self.flat:
                    hit = True
                if hit:
                    terminal_at = time.time()
            elif time.time() - terminal_at > 600:
                self.fail("payload printed its terminal "
                          "marker but the machine never "
                          "exited")
                self.terminal_break = True
                break
            time.sleep(0.05)
        # drain: the payload's last lines and its exit can
        # land inside one pump interval; read the sockets
        # out to EOF (or a short bound) so the transcript
        # the verdicts are read from is complete
        drain_end = time.time() + 5
        while time.time() < drain_end:
            before = len(self.flat) + len(self.svc)
            self.connect_vc()
            self.pump()
            if len(self.flat) + len(self.svc) == before \
                    and self.proc.poll() is not None:
                break
            time.sleep(0.05)
        if self.proc.poll() is None and not self.terminal_break:
            self.fail("qemu did not exit (snap run)")
            self.proc.kill()
        return self.finish()

    def finish(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
        rc = self.proc.wait() if self.proc else -1
        # drain: the payload's last lines and its exit can
        # land inside one pump interval, and whatever is
        # still sitting in the console sockets at exit
        # would otherwise never be read - the verdict would
        # be computed on a truncated transcript (the same
        # defect rounds 235/240/245 fixed in the sibling
        # drives).  Pump until a full pass adds nothing,
        # bounded so a wedged socket cannot hang the verdict.
        drain_deadline = time.time() + 5
        while time.time() < drain_deadline:
            before = len(self.flat) + len(self.svc)
            self.connect_vc()
            self.pump()
            if len(self.flat) + len(self.svc) == before:
                break
            time.sleep(0.05)
        self.flat_t = bytes(self.flat).replace(b"\r\n", b"\n") \
                                      .decode("utf-8", "replace")
        self.svc_t = bytes(self.svc).replace(b"\r\n", b"\n") \
                                    .decode("utf-8", "replace")
        terminal = any(m in self.flat_t for m in
                       ("SNAP-ALL-OK", "SNAP-HDRTAMPER-OK",
                        "SNAP-HASHTAMPER-OK", "SNAP-XIMAGE-OK",
                        "SNAP-DEFAULT-OK", "SNAP-RESTORE-OK",
                        "SNAP-FAIL"))
        ok_terminal = any(m in self.flat_t for m in
                          ("SNAP-ALL-OK", "SNAP-HDRTAMPER-OK",
                           "SNAP-HASHTAMPER-OK",
                           "SNAP-XIMAGE-OK", "SNAP-DEFAULT-OK")) \
            or (self.tag == "D"
                and "SNAP-RESTORE-OK" in self.flat_t)
        if ok_terminal and rc != 1:
            # the payload reported success; its 0 must
            # have come out of the isa-debug-exit device
            # as qemu's 1
            self.fail(f"payload exit code {rc}")
        elif rc != 1 and not terminal:
            self.fail(f"payload exit code {rc}")
        with open(f"{self.work}/{self.mode}.serial", "w") as f:
            f.write(self.flat_t)
        with open(f"{self.work}/{self.mode}.svc-serial", "w") as f:
            f.write(self.svc_t)
        return rc


def snap_expect(run, problems, flat_needles=(), flat_absent=(),
                svc_needles=(), svc_absent=()):
    for n in flat_needles:
        if n not in run.flat_t:
            problems.append(f"snap{run.tag}: missing flat "
                            f"marker: {n}")
    for n in flat_absent:
        if n in run.flat_t:
            problems.append(f"snap{run.tag}: unexpected flat "
                            f"marker: {n}")
    for n in svc_needles:
        if n not in run.svc_t:
            problems.append(f"snap{run.tag}: missing service "
                            f"line: {n}")
    for n in svc_absent:
        if n in run.svc_t:
            problems.append(f"snap{run.tag}: unexpected "
                            f"service line: {n}")
    problems += [f"snap{run.tag}: {p}" for p in run.problems]


def run_snap_suite(work):
    problems = []
    esp = os.path.join(work, "esp-snap.img")
    esp_x = os.path.join(work, "esp-snapx.img")
    esp_def = os.path.join(work, "esp-snapdef.img")
    for p in (esp, esp_x, esp_def):
        if not os.path.exists(p):
            print(f"FAIL snap: ESP image missing: {p}")
            return 1

    fresh = os.path.join(work, "disk3-fresh.img")
    taken = os.path.join(work, "disk3-taken.img")
    make_resv_disk(fresh)

    # A: a fresh reserved area.  Full boot by decision, a
    # file written, the snapshot taken, the service
    # restarted into the restore, then restarted again
    # into a decided full boot.
    r = SnapRun(work, esp, fresh, "A")
    r.run()
    snap_expect(r, problems,
                flat_needles=("SNAP-TAKEN", "SNAP-RESTORE-OK",
                              "SNAP-CONTINUE-OK", "SNAP-ALL-OK",
                              "present=0", "present=1",
                              "state=4"),
                flat_absent=("SNAP-REFUSED", "SNAP-FAIL"),
                svc_needles=("[snapstage] awaiting the boot "
                             "decision",
                             "[svcd] snapshot taken and "
                             "recorded",
                             "[svcd] resumed from a snapshot"))
    if r.svc_t.count("entropy mixed into the kernel pool") < 2:
        problems.append("snapA: entropy not mixed at both "
                        "configurations (first boot and "
                        "post-restore)")
    if problems:
        for p in problems:
            print(f"FAIL {p}")
        print("---- snapA flat tail ----")
        print(r.flat_t[-3000:])
        print("---- snapA service tail ----")
        print(r.svc_t[-3000:])
        return 1
    subprocess.run(["cp", fresh, taken], check=True)

    # B: the header is tampered with (a byte inside the
    # header sector): the restore is refused by name and
    # the full boot follows the program's second decision.
    bad = os.path.join(work, "disk3-hdrbad.img")
    subprocess.run(["cp", taken, bad], check=True)
    flip_byte(bad, RESV_LBA * 512 + 100)
    r = SnapRun(work, esp, bad, "B")
    r.run()
    snap_expect(r, problems,
                flat_needles=("header_ok=0", "SNAP-REFUSED -514",
                              "SNAP-HDRTAMPER-OK"),
                flat_absent=("SNAP-FAIL",),
                svc_absent=("[svcd] resumed from a snapshot",))

    # C: the image stream is tampered with (a byte past
    # the header): the header checks out, the whole-image
    # hash refuses the restore by name.
    bad = os.path.join(work, "disk3-imgbad.img")
    subprocess.run(["cp", taken, bad], check=True)
    flip_byte(bad, RESV_LBA * 512 + 512 + 100000)
    r = SnapRun(work, esp, bad, "C")
    r.run()
    snap_expect(r, problems,
                flat_needles=("header_ok=1", "SNAP-REFUSED -516",
                              "SNAP-HASHTAMPER-OK"),
                flat_absent=("SNAP-FAIL",),
                svc_absent=("[svcd] resumed from a snapshot",))

    # D: the pristine taken disk, restored at the first
    # boot's decision.
    r = SnapRun(work, esp, taken, "D")
    r.run()
    snap_expect(r, problems,
                flat_needles=("present=1", "header_ok=1",
                              "SNAP-RESTORE-OK"),
                flat_absent=("SNAP-FAIL", "SNAP-REFUSED"),
                svc_needles=("[svcd] resumed from a snapshot",))

    # E: the same disk under a different service image:
    # the restore is refused by name (the snapshot does
    # not cross images).
    r = SnapRun(work, esp_x, taken, "E")
    r.run()
    snap_expect(r, problems,
                flat_needles=("present=1", "SNAP-REFUSED -515",
                              "SNAP-XIMAGE-OK"),
                flat_absent=("SNAP-FAIL",),
                svc_absent=("[svcd] resumed from a snapshot",))

    # F: no decision callback registered: the full boot,
    # by the settled default, snapshot notwithstanding.
    r = SnapRun(work, esp_def, taken, "F")
    r.run()
    snap_expect(r, problems,
                flat_needles=("SNAP-DEFAULT-OK",),
                flat_absent=("SNAP-FAIL", "SNAP-DECIDE"),
                svc_needles=("[snapstage] awaiting the boot "
                             "decision",
                             "[svc-init] service image init"),
                svc_absent=("[svcd] resumed from a snapshot",))

    if problems:
        for p in problems:
            print(f"FAIL {p}")
        return 1
    print("ok: snap: run verified (six boots: fresh "
          "take+restore+continue, header tamper, image "
          "tamper, boot restore, cross-image, default)")
    return 0


if __name__ == "__main__":
    main()
