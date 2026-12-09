#!/usr/bin/env python3
"""Drive one stdio acceptance run under qemu-system.

Boots the payload with a bidirectional serial socket (the
suite must be able to type the input lines) and a monitor
socket (for the screendump that proves the printf battery
reached the display, not only the serial line).

Checks, in order:
  - the printf battery appears verbatim in the transcript;
  - a screendump taken at STDIO-SCREEN-DONE shows the text
    (lit-pixel count over the battery rows);
  - the two typed input lines come back as ECHO / SUM;
  - the sscanf and file-phase markers and digests match;
  - the TFS image dumped over the serial line parses and
    holds exactly the expected final bytes;
  - qemu exits with the payload's exit code 0 (per-arch
    decoding: x86 isa-debug-exit gives (rc<<1)|1, aarch64
    semihosting and the riscv finisher give rc).
"""
import base64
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


def check_image(img):
    """Verify the final TFS image; returns a list of problems."""
    bad = []
    if len(img) != 32768:
        return [f"image size {len(img)} != 32768"]
    if img[0:8] != b"TINYCFS1":
        return ["image magic missing"]
    entries = {}
    for idx in range(16):
        base = 512 + idx * 64
        if img[base] == 0:
            continue
        name = img[base:base + 40].split(b"\0")[0].decode()
        typ = img[base + 40]
        start, size, cap = struct.unpack_from("<III", img,
                                              base + 44)
        mtime = struct.unpack_from("<Q", img, base + 56)[0]
        entries[name] = (typ, start, size, cap, mtime)
    want_names = {"HELLO.TXT", "DATA.BIN", "SUB", "OUT.TXT"}
    if set(entries) != want_names:
        bad.append(f"entries {sorted(entries)} != {sorted(want_names)}")
        return bad

    def content(name):
        typ, start, size, cap, mtime = entries[name]
        return img[start * 512:start * 512 + size]

    if content("HELLO.TXT") != HELLO:
        bad.append("HELLO.TXT content changed")
    if entries["HELLO.TXT"][4] != 1700000000:
        bad.append("HELLO.TXT mtime changed")
    if content("DATA.BIN") != bytes(pattern(i) for i in range(4096)):
        bad.append("DATA.BIN content changed")
    if entries["SUB"][0] != 2:
        bad.append("SUB is not a directory entry")
    if content("OUT.TXT") != expected_out():
        got = content("OUT.TXT")
        want = expected_out()
        bad.append(f"OUT.TXT mismatch: len {len(got)} vs {len(want)}")
    return bad


def check_ppm(path):
    data = open(path, 'rb').read()
    idx = 0

    def tok():
        nonlocal idx
        while idx < len(data):
            c = data[idx:idx + 1]
            if c == b'#':
                while idx < len(data) and data[idx:idx + 1] != b'\n':
                    idx += 1
            elif c.isspace():
                idx += 1
            else:
                break
        start = idx
        while idx < len(data) and not data[idx:idx + 1].isspace():
            idx += 1
        return data[start:idx]

    if tok() != b'P6':
        return "not a P6 ppm"
    w, h = int(tok()), int(tok())
    int(tok())
    idx += 1
    px = data[idx:]
    if (w, h) != (640, 480):
        return f"geometry {w}x{h}, want 640x480"
    lit = 0
    for y in range(0, 340):
        row = y * w * 3
        for x in range(w):
            o = row + x * 3
            if px[o] or px[o + 1] or px[o + 2]:
                lit += 1
    if lit < 1500:
        return f"only {lit} lit pixels in the battery rows"
    return None


class Run:
    def __init__(self, arch, work):
        self.arch = arch
        self.work = work
        self.ser_path = os.path.join(work, f"{arch}.ser")
        self.mon_path = os.path.join(work, f"{arch}.mon")
        self.ppm_path = os.path.join(work, f"{arch}-stdio.ppm")
        self.transcript = bytearray()
        self.ser = None
        self.proc = None
        self.problems = []

    def fail(self, msg):
        self.problems.append(msg)

    def qemu_cmd(self):
        w = self.work
        cmd = [f"qemu-system-{self.arch}", "-m", "256",
               "-display", "none", "-no-reboot",
               "-device", "VGA",
               "-monitor", f"unix:{self.mon_path},server,nowait",
               "-chardev",
               f"socket,id=ser0,path={self.ser_path},server=on,wait=on",
               "-serial", "chardev:ser0"]
        if self.arch == "x86_64":
            cmd += ["-machine", "q35",
                    "-drive",
                    f"file={w}/x86_64-stdio.img,format=raw,if=ide",
                    "-boot", "order=c",
                    "-device",
                    "isa-debug-exit,iobase=0x501,iosize=0x04"]
        elif self.arch == "aarch64":
            cmd += ["-machine", "virt,gic-version=2,highmem=off",
                    "-cpu", "cortex-a57",
                    "-kernel", f"{w}/a64-stub.bin",
                    "-device",
                    f"loader,file={w}/aarch64-stdio.bin,addr=0x40100000",
                    "-semihosting"]
        elif self.arch == "riscv64":
            cmd += ["-machine", "virt", "-cpu", "rv64",
                    "-bios", "none",
                    "-kernel", f"{w}/rv-stub.bin",
                    "-device",
                    f"loader,file={w}/riscv64-stdio.bin,addr=0x80200000"]
        return cmd

    def pump(self):
        try:
            data = self.ser.recv(65536)
        except (BlockingIOError, OSError):
            return
        if data:
            self.transcript += data

    def wait_for(self, needle, timeout=60):
        deadline = time.time() + timeout
        while time.time() < deadline:
            if needle in self.transcript:
                return True
            if self.proc.poll() is not None:
                return needle in self.transcript
            self.pump()
            time.sleep(0.05)
        return needle in self.transcript

    def screendump(self):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(self.mon_path)
        s.settimeout(5)
        try:
            s.recv(4096)
        except OSError:
            pass
        s.sendall(f"screendump {self.ppm_path}\n".encode())
        try:
            # read until the (qemu) prompt returns: the command
            # is only known executed then; closing earlier can
            # make the monitor drop the line on disconnect
            s.settimeout(8)
            got = b""
            while b"(qemu)" not in got:
                chunk = s.recv(4096)
                if not chunk:
                    break
                got += chunk
        except OSError:
            pass
        s.close()
        last, stable = -1, 0
        deadline = time.time() + 10
        while time.time() < deadline:
            if os.path.exists(self.ppm_path):
                sz = os.path.getsize(self.ppm_path)
                if sz == last and sz > 100:
                    stable += 1
                    if stable >= 2:
                        return True
                last = sz
            time.sleep(0.2)
        return False

    def run(self):
        for p in (self.ser_path, self.mon_path, self.ppm_path):
            if os.path.exists(p):
                os.unlink(p)
        errlog = open(os.path.join(self.work,
                                   f"{self.arch}-stdio.qemu.log"),
                      "wb")
        self.proc = subprocess.Popen(self.qemu_cmd(), stdout=errlog,
                                     stderr=errlog)
        # connect to the serial socket
        deadline = time.time() + 15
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

        if not self.wait_for(b"STDIO-BOOT"):
            self.fail("no STDIO-BOOT beacon")
            return self.finish()
        if not self.wait_for(b"STDIO-SCREEN-DONE"):
            self.fail("printf battery never completed")
            return self.finish()
        if self.screendump():
            problem = check_ppm(self.ppm_path)
            if problem:
                self.fail(f"screendump: {problem}")
        else:
            self.fail("screendump never landed")

        if not self.wait_for(b"STDIO-INPUT-READY"):
            self.fail("input phase never became ready")
            return self.finish()
        self.ser.sendall(b"Tinyc 42 3.5\n")
        if not self.wait_for(b"STDIO-INPUT-READY2"):
            self.fail("second input wait never reached")
            return self.finish()
        self.ser.sendall(b"7 8\n")

        deadline = time.time() + 90
        while self.proc.poll() is None and time.time() < deadline:
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit")
            self.proc.kill()
        self.pump()
        return self.finish()

    def finish(self):
        if self.proc and self.proc.poll() is None:
            self.proc.kill()
        rc = self.proc.wait() if self.proc else -1
        text = bytes(self.transcript).replace(b"\r\n", b"\n") \
                                     .decode("utf-8", "replace")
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
                       "SVC-STARTING-ENOTCONN", "SVC-CLOSED-ENOTCONN",
                       "SVC-READY-OK", "SVC-DROP-ECONNRESET",
                       "SVC-BACK-OK"):
            if needle not in text:
                self.fail(f"missing transcript marker: {needle}")
        dirs = set(re.findall(r"DIR (\S+) (\d+)", text))
        want_dirs = {("HELLO.TXT", "1"), ("DATA.BIN", "1"),
                     ("SUB", "2"), ("OUT.TXT", "1")}
        if dirs != want_dirs:
            self.fail(f"DIR listing {sorted(dirs)} != "
                      f"{sorted(want_dirs)}")
        m = re.search(r"STDIO-IMAGE-BEGIN\n([A-Za-z0-9+/=\n]+)\n"
                      r"STDIO-IMAGE-END", text)
        if not m:
            self.fail("image dump missing")
        else:
            img = base64.b64decode(m.group(1))
            for problem in check_image(img):
                self.fail(f"image: {problem}")
        # exit code decoding
        if self.arch == "x86_64":
            prc = (rc - 1) // 2 if rc % 2 == 1 else -1
        else:
            prc = rc
        if prc != 0:
            self.fail(f"payload exit code {prc} (qemu status {rc})")
        log = os.path.join(self.work, f"{self.arch}-stdio.serial")
        with open(log, "w") as f:
            f.write(text)
        if self.problems:
            for p in self.problems:
                print(f"FAIL {self.arch}: {p}")
            print(f"---- transcript ({self.arch}) ----")
            print(text[-4000:])
            return 1
        print(f"ok: {self.arch}: stdio battery + input + files + "
              f"image verified")
        return 0


def main():
    arch, work = sys.argv[1], sys.argv[2]
    sys.exit(Run(arch, work).run())


if __name__ == "__main__":
    main()
