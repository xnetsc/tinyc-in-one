#!/usr/bin/env python3
"""Host-side driver for the input basics acceptance suite.

Connects to the guest's serial console (a unix socket; an
output-only tap on x86_64, the input line itself on the
serial-backend architectures) and to the qemu monitor,
then walks the payload through its phases:

  poll phase - inject the phase-A character stream (monitor
               sendkey on x86_64, raw serial bytes on the
               serial backends), assert the INPUT-LINE report
               and the full decoded event trace;
  irq phase  - same for phase B, which the payload must
               receive through its interrupt handler alone;
  caps phase - x86_64 only: Caps Lock toggling and an E0
               navigation key through sendkey.

After INPUT-DONE it takes a screendump and compares the
payload's evidence rows pixel for pixel against the same
strings rendered with the library's own font table - the
text the guest decoded and echoed, checked on the frame
the device actually scans out.

Usage: driver.py --arch x86_64|aarch64|riscv64
                 --serial SOCK --monitor SOCK --ppm PATH
                 --font tinycplat-display-font.c --log PATH
Exit status 0 and a final "INPUT-DRIVER-OK <arch>" line on
success; "INPUT-DRIVER-FAIL <what>" and the serial tail on
failure.
"""

import argparse
import re
import socket
import sys
import threading
import time

FG = (255, 255, 255)
BG = (16, 32, 64)

# expected event traces: (key, pressed 1/0, ch) in order.
# mods are asserted separately where they carry the point.
EV_A_X86 = [
    (0x78, 1, 0x78), (0x78, 0, 0),                    # x
    (0x110, 1, 0), (0x6B, 1, 0x4B), (0x6B, 0, 0), (0x110, 0, 0),  # shift-k -> K
    (0x39, 1, 0x39), (0x39, 0, 0),                    # 9
    (0x62, 1, 0x62), (0x62, 0, 0),                    # b (erased)
    (0x08, 1, 0x08), (0x08, 0, 0),                    # backspace
    (0x110, 1, 0), (0x34, 1, 0x24), (0x34, 0, 0), (0x110, 0, 0),  # shift-4 -> $
    (0x7A, 1, 0x7A), (0x7A, 0, 0),                    # z
    (0x0D, 1, 0x0D), (0x0D, 0, 0),                    # enter
]
EV_B_X86 = [
    (0x110, 1, 0), (0x72, 1, 0x52), (0x72, 0, 0), (0x110, 0, 0),  # shift-r -> R
    (0x37, 1, 0x37), (0x37, 0, 0),                    # 7
    (0x110, 1, 0), (0x32, 1, 0x40), (0x32, 0, 0), (0x110, 0, 0),  # shift-2 -> @
    (0x0D, 1, 0x0D), (0x0D, 0, 0),                    # enter
]
EV_CAPS_X86 = [
    (0x116, 1, 0), (0x116, 0, 0),                     # caps lock on
    (0x63, 1, 0x43), (0x63, 0, 0),                    # c -> C
    (0x116, 1, 0), (0x116, 0, 0),                     # caps lock off
    (0x63, 1, 0x63), (0x63, 0, 0),                    # c -> c
    (0x120, 1, 0), (0x120, 0, 0),                     # up (E0), no char
    (0x0D, 1, 0x0D), (0x0D, 0, 0),                    # enter
]
EV_A_SER = [
    (0x78, 1, 0x78), (0x4B, 1, 0x4B), (0x39, 1, 0x39), (0x62, 1, 0x62),
    (0x08, 1, 0x08), (0x24, 1, 0x24), (0x7A, 1, 0x7A), (0x0D, 1, 0x0D),
]
EV_B_SER = [
    (0x52, 1, 0x52), (0x37, 1, 0x37), (0x40, 1, 0x40), (0x0D, 1, 0x0D),
]

SENDKEY_A = ["x", "shift-k", "9", "b", "backspace", "shift-4", "z", "ret"]
SENDKEY_B = ["shift-r", "7", "shift-2", "ret"]
SENDKEY_CAPS = ["caps_lock", "c", "caps_lock", "c", "up", "ret"]
SER_A = b"xK9b\x7f$z\r"
SER_B = b"R7@\r"

EV_RE = re.compile(r"^EV 0x([0-9a-f]+) ([du]) m=0x([0-9a-f]+) c=0x([0-9a-f]+)$")


class Fail(Exception):
    pass


class Guest:
    def __init__(self, serial_path, monitor_path, log_path):
        self.serial_path = serial_path
        self.monitor_path = monitor_path
        self.buf = bytearray()
        self.lock = threading.Lock()
        self.stop = False
        self.log = open(log_path, "wb")
        self.sock = None
        self.thread = threading.Thread(target=self._reader, daemon=True)

    def connect(self, timeout=60):
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                self.sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
                self.sock.connect(self.serial_path)
                break
            except OSError:
                self.sock = None
                time.sleep(0.25)
        if self.sock is None:
            raise Fail("serial socket never connectable")
        self.sock.settimeout(0.2)
        self.thread.start()

    def _reader(self):
        while not self.stop:
            try:
                data = self.sock.recv(4096)
            except socket.timeout:
                continue
            except OSError:
                return
            if not data:
                return
            with self.lock:
                self.buf += data
            self.log.write(data)
            self.log.flush()

    def text(self):
        with self.lock:
            return bytes(self.buf).decode("utf-8", "replace")

    def wait_for(self, needle, timeout=180):
        deadline = time.time() + timeout
        while time.time() < deadline:
            if needle in self.text():
                return
            if "INPUT-FAIL" in self.text():
                raise Fail(f"guest reported INPUT-FAIL while waiting for {needle!r}")
            time.sleep(0.1)
        raise Fail(f"timeout waiting for {needle!r}")

    def events_since(self, mark):
        """All EV trace events at or after character offset mark."""
        out = []
        for line in self.text()[mark:].splitlines():
            m = EV_RE.match(line.strip())
            if m:
                out.append((int(m.group(1), 16),
                            1 if m.group(2) == "d" else 0,
                            int(m.group(4), 16),
                            int(m.group(3), 16)))
        return out

    def mark(self):
        return len(self.text())

    def write_serial(self, data, pace=0.06):
        for b in data:
            self.sock.sendall(bytes([b]))
            time.sleep(pace)

    def monitor(self, cmd):
        s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        s.connect(self.monitor_path)
        s.settimeout(5)
        try:
            s.recv(4096)
        except OSError:
            pass
        s.sendall((cmd + "\n").encode())
        time.sleep(0.25)
        try:
            s.recv(4096)
        except OSError:
            pass
        s.close()

    def sendkeys(self, keys, pace=0.3):
        for k in keys:
            self.monitor(f"sendkey {k}")
            time.sleep(pace)


def check_events(guest, mark, want, mods_checks, what):
    got = guest.events_since(mark)
    got3 = [(k, p, c) for (k, p, c, _m) in got]
    if got3 != want:
        raise Fail(f"{what}: event trace mismatch\n  want {want}\n  got  {got3}")
    for idx, bit in mods_checks:
        if not (got[idx][3] & bit):
            raise Fail(f"{what}: event {idx} mods {got[idx][3]:#x} lacks bit {bit:#x}")


def load_font(path):
    src = open(path).read()
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)  # per-glyph comments
    body = src[src.index("tinycplat_disp_font8x16"):]
    body = body[body.index("{"):body.index("};")]
    vals = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", body)]
    if len(vals) != 95 * 16:
        raise Fail(f"font table has {len(vals)} bytes, want 1520")
    return [vals[i * 16:(i + 1) * 16] for i in range(95)]


def check_ppm(path, font, strings):
    data = open(path, "rb").read()
    idx = 0

    def tok():
        nonlocal idx
        while idx < len(data):
            c = data[idx:idx + 1]
            if c == b"#":
                while idx < len(data) and data[idx:idx + 1] != b"\n":
                    idx += 1
            elif c.isspace():
                idx += 1
            else:
                break
        start = idx
        while idx < len(data) and not data[idx:idx + 1].isspace():
            idx += 1
        return data[start:idx]

    if tok() != b"P6":
        raise Fail("screendump is not a P6 ppm")
    w, h = int(tok()), int(tok())
    int(tok())
    idx += 1
    px = data[idx:]
    if (w, h) != (640, 480):
        raise Fail(f"screendump geometry {w}x{h}, want 640x480")

    def pix(x, y):
        o = (y * w + x) * 3
        return (px[o], px[o + 1], px[o + 2])

    if pix(320, 400) != BG:
        raise Fail(f"background pixel (320,400) is {pix(320, 400)}, want {BG}")
    for s, col, row in strings:
        for ci, ch in enumerate(s):
            glyph = font[ord(ch) - 32]
            for gy in range(16):
                bits = glyph[gy]
                for gx in range(8):
                    want = FG if (bits >> (7 - gx)) & 1 else BG
                    got = pix((col + ci) * 8 + gx, row * 16 + gy)
                    if got != want:
                        raise Fail(
                            f"text {s!r} at cell ({col},{row}): pixel "
                            f"({(col + ci) * 8 + gx},{row * 16 + gy}) "
                            f"want {want} got {got}")
    print("INPUT-PPM-OK strings=" + ",".join(repr(s) for s, _c, _r in strings))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--arch", required=True)
    ap.add_argument("--serial", required=True)
    ap.add_argument("--monitor", required=True)
    ap.add_argument("--ppm", required=True)
    ap.add_argument("--font", required=True)
    ap.add_argument("--log", required=True)
    args = ap.parse_args()

    guest = Guest(args.serial, args.monitor, args.log)
    try:
        guest.connect()
        if args.arch == "aarch64":
            guest.wait_for("INPUT-PROBE pl050=0")
        backend = {"x86_64": "ps2-8042", "aarch64": "serial",
                   "riscv64": "serial"}[args.arch]
        guest.wait_for(f"INPUT-BACKEND {backend}")
        if args.arch == "x86_64":
            guest.wait_for("INPUT-8042 mode=")
            m = re.search(r"INPUT-8042 mode=0x([0-9a-f]+)", guest.text())
            mode = int(m.group(1), 16)
            # read back after open(poll): translation on and the
            # keyboard port enabled are the init contract; the
            # keyboard-interrupt bit is off because the poll
            # phase disarms it - the irq phase proves it arms.
            if not (mode & 0x40) or mode & 0x10:
                raise Fail(f"8042 mode byte {mode:#x}: want XLATE set, "
                           "DISABLE_KBD clear")

        # ---- poll phase ----
        guest.wait_for("INPUT-READY poll")
        mark = guest.mark()
        if args.arch == "x86_64":
            guest.sendkeys(SENDKEY_A)
        else:
            guest.write_serial(SER_A)
        guest.wait_for("INPUT-LINE poll:xK9$z")
        if args.arch == "x86_64":
            check_events(guest, mark, EV_A_X86, [(3, 0x01)], "poll phase")
        else:
            check_events(guest, mark, EV_A_SER, [], "poll phase")
        print("INPUT-PHASE-OK poll")

        # ---- irq phase ----
        guest.wait_for("INPUT-READY irq")
        mark = guest.mark()
        if args.arch == "x86_64":
            guest.sendkeys(SENDKEY_B)
        else:
            guest.write_serial(SER_B)
        guest.wait_for("INPUT-LINE irq:R7@")
        if args.arch == "x86_64":
            check_events(guest, mark, EV_B_X86, [(1, 0x01), (7, 0x01)],
                         "irq phase")
        else:
            check_events(guest, mark, EV_B_SER, [], "irq phase")
        print("INPUT-PHASE-OK irq")

        strings = [("TINYC INPUT 149", 2, 2), ("xK9$z", 2, 5), ("R7@", 2, 7)]

        # ---- caps phase (x86_64 only) ----
        if args.arch == "x86_64":
            guest.wait_for("INPUT-READY caps")
            mark = guest.mark()
            guest.sendkeys(SENDKEY_CAPS)
            guest.wait_for("INPUT-LINE caps:Cc")
            check_events(guest, mark, EV_CAPS_X86, [(2, 0x40)], "caps phase")
            print("INPUT-PHASE-OK caps")
            strings.append(("Cc", 2, 9))

        guest.wait_for("INPUT-DONE")
        guest.monitor(f"screendump {args.ppm}")
        deadline = time.time() + 30
        import os
        last = -1
        while time.time() < deadline:
            if os.path.exists(args.ppm):
                sz = os.path.getsize(args.ppm)
                if sz == last and sz > 100:
                    break
                last = sz
            time.sleep(0.3)
        else:
            raise Fail("screendump never settled")
        check_ppm(args.ppm, load_font(args.font), strings)
        print(f"INPUT-DRIVER-OK {args.arch}")
        return 0
    except Fail as e:
        print(f"INPUT-DRIVER-FAIL {e}")
        tail = guest.text()[-3000:]
        print("---- serial tail ----")
        print(tail)
        return 1
    finally:
        guest.stop = True


if __name__ == "__main__":
    sys.exit(main())
