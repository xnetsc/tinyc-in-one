#!/usr/bin/env python3
"""Drive one riscv64 peer-suite run under qemu-system-riscv64.

    drive_riscv64.py <stdio|peer> <work>

The machine: qemu virt, 4 harts, 1 GiB of RAM, no firmware
but the suite's own entry stub (-bios none, the stub is
the -kernel image): the stub is the machine's M-mode
firmware - it partitions the machine by the plan the
loader devices place beside it, starts the service Linux
in S-mode on harts 1..3, stays resident as its SBI, and
enters the flat payload in M-mode on hart 0.  The loader
devices place peerplan-riscv64.bin at the stub's plan
address, the service image at its staging address, and
the payload at the plan's flat payload base.

Two consoles, one per operating system, so the
transcripts never contend: the UART is the flat program's
(its input lines are typed there in stdio mode), and the
service Linux's console is a virtio console port, captured
on its own socket.  Devices: an e1000 on slot 1 behind
user networking (the host peer is 10.0.2.2), an NVMe on
slot 2 carrying the MBR disk (FAT32 + ext4), an NVMe on
slot 3 carrying the NTFS disk - the machine's own
devices, which the partition gives to the service Linux
whole.

stdio mode boots the unmodified round-151 payload bound
to the peer channel backend and checks the battery, the
gate markers and the FAT contents host-side, exactly as
the nested suite does.  peer mode boots
tests/peer/peer_riscv.c (peer.c with only the
architecture's own supported() probe exchanged) and
checks both transcripts: the flat side's phase markers
and the service side's own log, including its second
boot after the self-restart.

The payload's return reaches the stub, which writes the
test finisher: 0x5555 (pass) ends qemu with status 0, a
failure code ends it with that code.
"""
import os
import re
import shutil
import socket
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

PLAN_PA = 0x80110000
SVCIMG_PA = 0x99000000
PAYLOAD_PA = 0xA0100000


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
            # mdir -b prints a directory entry with a
            # trailing slash ("::/SUB/"); the entry's name
            # is what is wanted here, not the empty string
            # after that slash
            names.add(line.rstrip("/").rsplit("/", 1)[-1])
    want = {"HELLO.TXT", "DATA.BIN", "SUB", "OUT.TXT"}
    if names != want:
        problems.append(f"FAT listing {sorted(names)} != {sorted(want)}")
    if fat_content(work, "HELLO.TXT") != HELLO:
        problems.append("HELLO.TXT content changed on disk")
    if fat_content(work, "DATA.BIN") != bytes(pattern(i) for i in range(4096)):
        problems.append("DATA.BIN content changed on disk")
    if fat_content(work, "OUT.TXT") != expected_out():
        problems.append("OUT.TXT content differs on disk")


def qemu_binary():
    p = os.environ.get("TINYC_QEMU_RISCV64")
    if p:
        return p
    p = shutil.which("qemu-system-riscv64")
    if p:
        return p
    return os.path.expanduser(
        "~/workspace/envs/qemu-shim-bin/qemu-system-riscv64")


class Run:
    def __init__(self, mode, work):
        self.mode = mode
        self.work = work
        self.ser_path = os.path.join(work, f"{mode}-rv.ser")
        self.vc_path = os.path.join(work, f"{mode}-rv.vc")
        self.flat = bytearray()     # the UART transcript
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
            qemu_binary(),
            "-machine", "virt",
            "-cpu", "rv64", "-smp", "4", "-m", "1024",
            "-bios", "none",
            "-kernel", f"{w}/stub-riscv64.bin",
            "-device", f"loader,file={w}/peerplan-riscv64.bin,"
                       f"addr={PLAN_PA:#x}",
            "-device", f"loader,file={w}/service-riscv64-peer.img,"
                       f"addr={SVCIMG_PA:#x}",
            "-device", f"loader,file={w}/riscv64-{self.mode}.bin,"
                       f"addr={PAYLOAD_PA:#x}",
            "-chardev",
            f"socket,id=ser0,path={self.ser_path},server=on,wait=on",
            "-serial", "chardev:ser0",
            "-chardev",
            f"socket,id=vc0,path={self.vc_path},server=on,wait=off",
            "-device", "virtio-serial-pci,addr=4",
            "-device", "virtconsole,chardev=vc0",
            "-display", "none", "-no-reboot",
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
        if self.mode == "peer":
            peer_log = open(f"{w}/peer-rv-host.log", "wb")
            self.peer = subprocess.Popen(
                [sys.executable,
                 os.path.join(os.path.dirname(
                     os.path.abspath(__file__)),
                     "..", "svc", "peer.py")],
                stdout=peer_log, stderr=peer_log)
            time.sleep(0.5)
        errlog = open(f"{w}/{self.mode}-rv.qemu.log", "wb")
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
        # drain the consoles before judging the run: the
        # payload prints its last markers and exits the
        # machine in one burst, and whatever still sits in
        # the socket buffers at that point is part of the
        # transcript - measured on this harness, a loaded
        # host stretched the pump cadence past the exit and
        # the tail (SVC-READY-OK onward) was lost while the
        # guest's own disk writes proved it had completed
        for _ in range(40):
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
        if rc != 0:
            self.fail(f"payload exit code {rc}")
        with open(f"{self.work}/{self.mode}-rv.serial", "w") as f:
            f.write(flat)
        with open(f"{self.work}/{self.mode}-rv.svc-serial", "w") as f:
            f.write(svc)
        if self.problems:
            for p in self.problems:
                print(f"FAIL {self.mode}-rv: {p}")
            print(f"---- flat transcript tail ({self.mode}-rv) ----")
            print(flat[-4000:])
            print(f"---- service transcript tail ({self.mode}-rv) ----")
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
        print(f"ok: {self.mode}-rv: run verified")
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
        if "tinyc peer stub: peer service released" not in flat:
            self.fail("stub did not report the partition")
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
                       "PEER-KEXEC-BACK-OK", "PEER-COVE-OK",
                       "PEER-NOVM-OK",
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
    mode, work = sys.argv[1], sys.argv[2]
    sys.exit(Run(mode, work).run())


if __name__ == "__main__":
    main()
