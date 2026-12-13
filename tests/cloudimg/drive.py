#!/usr/bin/env python3
"""Drive one cloud-image acceptance run under
qemu-system-aarch64.

    drive.py <stdio-pci|stdio-mmio|probe> <work> <image>

The machine is the peer seat's machine (qemu virt, 4
vCPUs, 1 GiB, AAVMF in pflash, the partition plan in the
image's ESP): the stub partitions the machine, the
service Linux and the flat program boot side by side,
and the only disk in the machine is the deployment image
itself, attached over virtio-blk.

  stdio-pci   the cloud shape: virtio over PCI.  Boots
              the unmodified round-151 stdio payload;
              the file battery runs against the image's
              own data partition, mounted by the service
              kernel off the virtio disk.
  stdio-mmio  the QEMU-native shape: the same image,
              the same payload, virtio over the virt
              machine's mmio transports.
  probe       the cloud shape with the probe payload
              (cloud.c): capability and file evidence
              from the flat side, a TCP round trip to the
              host peer through the service kernel's
              virtio-net device, and a pcap capture of
              the link as the frame-level evidence.

The service console is a virtio console port in both
transports' PCI and mmio forms, captured on its own
socket, exactly as in the peer suite.
"""
import os
import re
import shutil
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
SVC_MAC = bytes((0x52, 0x54, 0x00, 0x12, 0x34, 0x56))


def pattern(i):
    return (i * 7 + 3) & 0xFF


def expected_out():
    body = bytearray(b"OUT 42\n")
    body += bytes(pattern(1000 + i) for i in range(600))
    body[10] = ord('X')
    body[11] = ord('Y')
    body[12] = ord('Z')
    body += b"TAIL\n"
    return bytes(body)


def gpt_data_partition(img):
    """(lba, sectors) of partition 2 of a GPT image."""
    with open(img, "rb") as f:
        f.seek(512)
        hdr = f.read(512)
        assert hdr[:8] == b"EFI PART", "no GPT header"
        elba, = struct.unpack_from("<Q", hdr, 72)
        count, esize = struct.unpack_from("<II", hdr, 80)
        f.seek(elba * 512)
        entries = f.read(count * esize)
    e = entries[128:256]
    first, last = struct.unpack_from("<QQ", e, 32)
    return first, last - first + 1


def extract_data(work, img, name):
    lba, count = gpt_data_partition(img)
    out = os.path.join(work, name)
    subprocess.run(["dd", f"if={img}", f"of={out}",
                    "bs=512", f"skip={lba}", f"count={count}",
                    "status=none"], check=True)
    return out


def fat_content(work, img, name):
    fat = extract_data(work, img, "fat-check.img")
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    r = subprocess.run(["mtype", "-i", fat, f"::/{name}"],
                       capture_output=True, env=env)
    return r.stdout


def verify_fat_stdio(work, img, problems):
    fat = extract_data(work, img, "fat-check.img")
    env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    listing = subprocess.run(["mdir", "-b", "-i", fat, "::/"],
                             capture_output=True, env=env)
    names = set()
    for line in listing.stdout.decode("utf-8", "replace") \
            .splitlines():
        line = line.strip()
        if line:
            # mtools >= 4.0.43 lists directories with a
            # trailing slash ("::/SUB/"); the entry's name
            # is the last component before that slash
            names.add(line.rstrip("/").rsplit("/", 1)[-1])
    want = {"HELLO.TXT", "DATA.BIN", "SUB", "OUT.TXT"}
    if names != want:
        problems.append(
            f"FAT listing {sorted(names)} != {sorted(want)}")
    if fat_content(work, img, "HELLO.TXT") != HELLO:
        problems.append("HELLO.TXT content changed on disk")
    if fat_content(work, img, "DATA.BIN") != \
            bytes(pattern(i) for i in range(4096)):
        problems.append("DATA.BIN content changed on disk")
    if fat_content(work, img, "OUT.TXT") != expected_out():
        problems.append("OUT.TXT content differs on disk")


def pcap_frames(path):
    """yield (src, dst) MAC pairs from a pcap file"""
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 24 or data[:4] != b"\xd4\xc3\xb2\xa1":
        return
    off = 24
    while off + 16 <= len(data):
        _, _, caplen, _ = struct.unpack_from("<IIII", data,
                                             off)
        off += 16
        frame = data[off:off + caplen]
        off += caplen
        if len(frame) >= 14:
            yield frame[6:12], frame[0:6]


class Run:
    def __init__(self, mode, work, image):
        self.mode = mode
        self.work = work
        self.image = image
        self.ser_path = os.path.join(work, f"{mode}.ser")
        self.vc_path = os.path.join(work, f"{mode}.vc")
        self.flat = bytearray()
        self.svc = bytearray()
        self.problems = []
        self.proc = None
        self.ser = None
        self.vcon = None
        self.peer = None

    def fail(self, msg):
        self.problems.append(msg)

    def qemu_cmd(self):
        w = self.work
        pci = self.mode != "stdio-mmio"
        # each boot gets its own copy of the staged NVRAM:
        # the vars file is writable firmware state, and the
        # boot entries one leg's firmware writes are paths
        # into that leg's device topology - with the file
        # shared, the pci leg's entries steer the mmio
        # leg's firmware to its internal shell instead of
        # the virtio-mmio ESP (measured on this harness;
        # the same image boots from a pristine vars copy)
        vars_fd = os.path.join(w, f"{self.mode}-vars.fd")
        shutil.copyfile(os.path.join(w, "aavmf-vars.fd"),
                        vars_fd)
        cmd = [
            "qemu-system-aarch64",
            "-machine", "virt,gic-version=2,highmem=off",
            "-cpu", "cortex-a57", "-smp", "4", "-m", "1024",
            "-drive", "if=pflash,format=raw,readonly=on,"
                      f"file={w}/aavmf-code.fd,unit=0",
            "-drive", f"if=pflash,format=raw,"
                      f"file={vars_fd},unit=1",
            "-chardev",
            f"socket,id=ser0,path={self.ser_path},"
            "server=on,wait=on",
            "-serial", "chardev:ser0",
            "-chardev",
            f"socket,id=vc0,path={self.vc_path},"
            "server=on,wait=off",
            "-device", "ramfb",
            "-display", "none", "-semihosting", "-no-reboot",
            "-drive", f"file={self.image},format=raw,"
                      "if=none,id=d0",
        ]
        if pci:
            cmd += [
                "-device", "virtio-serial-pci,addr=4",
                "-device", "virtconsole,chardev=vc0",
                "-device", "virtio-blk-pci,addr=2,drive=d0",
                "-netdev", "user,id=n0",
            ]
            if self.mode == "probe":
                cmd += [
                    "-object",
                    f"filter-dump,id=f0,netdev=n0,"
                    f"file={w}/probe.pcap",
                ]
            cmd += [
                "-device",
                "virtio-net-pci,addr=3,netdev=n0,"
                "mac=52:54:00:12:34:56",
            ]
        else:
            cmd += [
                "-device", "virtio-serial-device",
                "-device", "virtconsole,chardev=vc0",
                "-device", "virtio-blk-device,drive=d0",
                "-netdev", "user,id=n0",
                "-device",
                "virtio-net-device,netdev=n0,"
                "mac=52:54:00:12:34:56",
            ]
        return cmd

    def pump(self):
        for sock, buf in ((self.ser, "flat"),
                          (self.vcon, "svc")):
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
            s = socket.socket(socket.AF_UNIX,
                              socket.SOCK_STREAM)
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
                return needle in (self.svc if svc
                                  else self.flat)
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        return needle in (self.svc if svc else self.flat)

    def run(self):
        w = self.work
        for p in (self.ser_path, self.vc_path):
            if os.path.exists(p):
                os.unlink(p)
        if self.mode == "probe":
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
                                     stdout=errlog,
                                     stderr=errlog)
        deadline = time.time() + 30
        while time.time() < deadline:
            try:
                self.ser = socket.socket(
                    socket.AF_UNIX, socket.SOCK_STREAM)
                self.ser.connect(self.ser_path)
                break
            except OSError:
                self.ser = None
                if self.proc.poll() is not None:
                    self.fail("qemu exited before serial "
                              "connect")
                    return self.finish()
                time.sleep(0.1)
        if self.ser is None:
            self.fail("serial socket never appeared")
            return self.finish()
        self.ser.setblocking(False)

        if self.mode.startswith("stdio"):
            self.run_stdio()
        else:
            self.run_probe()
        return self.finish()

    def run_stdio(self):
        if not self.wait_for(b"STDIO-INPUT-READY", 900):
            self.fail("stdio input phase never became ready")
            return
        self.ser.sendall(b"Tinyc 42 3.5\n")
        if not self.wait_for(b"STDIO-INPUT-READY2", 180):
            self.fail("stdio second input wait never reached")
            return
        self.ser.sendall(b"7 8\n")
        deadline = time.time() + 2400
        while self.proc.poll() is None and \
                time.time() < deadline:
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (stdio run)")
            self.proc.kill()

    def run_probe(self):
        deadline = time.time() + 1200
        while self.proc.poll() is None and \
                time.time() < deadline:
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (probe run)")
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
        if self.mode.startswith("stdio"):
            self.check_stdio(flat, svc)
        else:
            self.check_probe(flat, svc)
        if rc != 0:
            self.fail(f"payload exit code {rc}")
        with open(f"{self.work}/{self.mode}.serial",
                  "w") as f:
            f.write(flat)
        with open(f"{self.work}/{self.mode}.svc-serial",
                  "w") as f:
            f.write(svc)
        if self.problems:
            for p in self.problems:
                print(f"FAIL {self.mode}: {p}")
            print(f"---- flat transcript tail "
                  f"({self.mode}) ----")
            print(flat[-4000:])
            print(f"---- service transcript tail "
                  f"({self.mode}) ----")
            print(svc[-4000:])
            return 1
        print(f"ok: {self.mode}: run verified")
        return 0

    def check_stdio(self, flat, svc):
        if "STDIO-FAIL" in flat:
            m = re.search(r"STDIO-FAIL \d+", flat)
            self.fail(f"payload reported {m.group(0)}")
        if BATTERY not in flat:
            self.fail("printf battery not verbatim in "
                      "transcript")
        for needle in ("SS 31 8 -77 123 45 abc hi",
                       "SSCANF-OK",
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
        if "[svc-init] service image init" not in svc:
            self.fail("service init line missing on its "
                      "console")
        if "peer plan found" not in flat:
            self.fail("stub did not report the peer plan")
        verify_fat_stdio(self.work, self.image,
                         self.problems)

    def check_probe(self, flat, svc):
        if "CLOUD-FAIL" in flat:
            m = re.search(r"CLOUD-FAIL \d+", flat)
            self.fail(f"payload reported {m.group(0)}")
        for needle in ("CLOUD-BOOT", "CLOUD-READY caps=",
                       "CLOUD-FILE-OK", "CLOUD-NET-OK",
                       "CLOUD-NOVM supported=0",
                       "CLOUD-ALL-OK"):
            if needle not in flat:
                self.fail(f"missing flat marker: {needle}")
        m = re.search(r"CLOUD-READY caps=([0-9a-f]+)", flat)
        if m:
            caps = int(m.group(1), 16)
            if not caps & 0x1:
                self.fail(f"caps {caps:#x} lacks the FAT "
                          "filesystem bit")
        if "[svc-init] service image init" not in svc:
            self.fail("service init line missing on its "
                      "console")
        # frame-level evidence: the capture must hold
        # frames the service's virtio-net device sent and
        # frames addressed back to it
        pcap = os.path.join(self.work, "probe.pcap")
        frames = list(pcap_frames(pcap)) \
            if os.path.exists(pcap) else []
        sent = [f for f in frames if f[0] == SVC_MAC]
        back = [f for f in frames if f[1] == SVC_MAC]
        print(f"probe: pcap frames={len(frames)} "
              f"from-service={len(sent)} "
              f"to-service={len(back)}")
        if not sent:
            self.fail("pcap holds no frame sent by the "
                      "service's virtio-net device")
        if not back:
            self.fail("pcap holds no frame addressed to "
                      "the service's virtio-net device")


def main():
    mode, work, image = sys.argv[1], sys.argv[2], sys.argv[3]
    sys.exit(Run(mode, work, image).run())


if __name__ == "__main__":
    main()
