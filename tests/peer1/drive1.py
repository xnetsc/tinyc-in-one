#!/usr/bin/env python3
"""QEMU driver for the peer seat's second phase (the
single-CPU co-kernel seat): the first phase's harness
(drive.py) with one processor instead of four, and the
peer1 payload's own transcript checks.

    drive1.py stdio <work> <esp-image>   the 151 program,
                                         unmodified, over
                                         the co-kernel
                                         channel
    drive1.py peer1 <work> <esp-image>   the peer1 legs

Exit 0 = the run verified.
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(
    os.path.abspath(__file__)), "..", "peer"))
import drive as drv


class Run1(drv.Run):
    def qemu_cmd(self):
        cmd = super().qemu_cmd()
        # the one machine difference: a single CPU, the
        # one the two domains share
        cmd[cmd.index("-smp") + 1] = "1"
        return cmd

    def run_peer(self):
        # drv.Run.run() sends every non-stdio mode here
        deadline = time.time() + 3000
        while self.proc.poll() is None and time.time() < deadline:
            self.connect_vc()
            self.pump()
            time.sleep(0.05)
        if self.proc.poll() is None:
            self.fail("qemu did not exit (peer1 run)")
            self.proc.kill()
        # drain the consoles: the payload's last lines
        # and its power-off are one burst - when the
        # process exits, whatever the loop's last pump
        # did not read is still in the sockets, and the
        # checks below are entitled to all of it
        for _ in range(40):
            before = len(self.flat) + len(self.svc)
            self.connect_vc()
            self.pump()
            if len(self.flat) + len(self.svc) == before:
                break
            time.sleep(0.05)

    def check_peer(self, flat, svc):
        # the peer1 transcript checks (finish() routes
        # every non-stdio mode here)
        if "PEER1-FAIL" in flat:
            m = re.search(r"PEER1-FAIL \d+", flat)
            self.fail(f"payload reported {m.group(0)}")
        for needle in ("PEER1-BOOT", "PEER1-DESC-OK",
                       "PEER1-PIPE-OK",
                       "PEER1-FILE-OK", "PEER1-REENABLE-OK",
                       "PEER1-CORES-OK",
                       "PEER1-RSRC-DEFAULT-OK",
                       "PEER1-RSRC-CALLBACK-OK",
                       "PEER1-MEM-FLAT-OK", "PEER1-MEM-OK",
                       "PEER1-KEXEC-RESTARTING",
                       "PEER1-KEXEC-ENOTCONN",
                       "PEER1-KEXEC-BACK-OK", "PEER1-NOVM-OK",
                       "PEER1-ALL-OK"):
            if needle not in flat:
                self.fail(f"missing flat marker: {needle}")
        # the ready line, with the seat's storage
        # contract checked in numbers: the three
        # filesystem caps must all be present (the
        # network cap above them reflects the harness's
        # NIC, attached by both legs on purpose)
        m = re.search(r"PEER1-READY caps=([0-9a-f]+)", flat)
        if not m:
            self.fail("PEER1-READY line missing")
        elif int(m.group(1), 16) & 0x7 != 0x7:
            self.fail("PEER1-READY caps lack a filesystem cap")
        # the co-residency leg, in numbers: the service
        # heartbeat and both hand-over counters advanced
        # across three seconds of pure flat arithmetic
        m = re.search(r"PEER1-CORES hb (\d+) -> (\d+), "
                      r"to_kern \+(\d+), to_flat \+(\d+)",
                      flat)
        if not m:
            self.fail("PEER1-CORES line missing")
        else:
            hb0, hb1, tk, tf = (int(g) for g in m.groups())
            if not hb1 > hb0:
                self.fail("service heartbeat did not "
                          "advance during the flat spin")
            if tk == 0 or tf == 0:
                self.fail("hand-overs did not happen "
                          "during the flat spin")
        # the pipe's counters at the end
        m = re.search(r"PIPE-STATS hook=(\d+) to_flat=(\d+) "
                      r"to_kern=(\d+) ticks=(\d+)", flat)
        if not m:
            self.fail("PIPE-STATS line missing")
        else:
            hook, tf, tk, ticks = (int(g) for g in m.groups())
            if hook == 0 or tf == 0 or tk == 0:
                self.fail("pipe counters are zero")
        m = re.search(r"PEER1-MEM-SVC bytes=(\d+) first=(\d+)",
                      flat)
        if not m or int(m.group(1)) != 33554432:
            self.fail("service arena size wrong or missing")
        # resource requests: the default handler and the
        # registered callback both forwarded to the flat
        # console, and the service recorded the verdicts
        for needle in ("SVC-LOG-DEFAULT-MARKER",
                       "SVC-LOG-CALLBACK-MARKER"):
            if needle not in flat:
                self.fail(f"forwarded service log line "
                          f"missing on the flat console: "
                          f"{needle}")
        for needle in ("[svcwork] rsrc default: status=1",
                       "[svcwork] rsrc callback: status=1"):
            if needle not in svc:
                self.fail(f"missing service marker: {needle}")
        # the service side's own evidence: the kernel
        # booted twice (initial + self-restart), the
        # pipe was found and armed in both boots.  The
        # counts use lines the service log channel
        # actually carries: the kernel's banner and the
        # hook's initcall line both fall in the window
        # before the virtio console's port opens (the
        # guest's first ~second of output never reaches
        # the host - measured on this harness in both
        # boots), so a boot is counted by the kernel's
        # own late-init line, and the hook's
        # initialisation by the arm it makes possible:
        # the module only arms when the hook has
        # published its transition table, and the arm
        # line carries that table's address.
        if svc.count("Freeing unused kernel memory") < 2:
            self.fail("service kernel did not boot twice "
                      "(initial + self-restart)")
        if svc.count("[svc-init] service image init") < 2:
            self.fail("service init did not run twice")
        if svc.count("tinycpipe: co-kernel pipe armed") < 2:
            self.fail("pipe hook did not initialise and "
                      "arm in both boots")
        if svc.count("[svcwork] resource worker ready") < 2:
            self.fail("resource worker did not come up "
                      "twice")
        for needle in ("[svcwork] arena claimed and patterned",
                       "[svcwork] arena verified and released",
                       "[svcwork] restart requested"):
            if needle not in svc:
                self.fail(f"missing service marker: {needle}")
        # the files the payload wrote, decoded host-side
        if drv.fat_content(self.work, "PEER1.TXT") != bytes(
                drv.pattern(i) for i in range(2000)):
            self.fail("PEER1.TXT content differs on disk")
        if drv.fat_content(self.work, "HELLO.TXT") != drv.HELLO:
            self.fail("HELLO.TXT content changed on disk")


def main():
    mode, work, esp = sys.argv[1], sys.argv[2], sys.argv[3]
    sys.exit(Run1(mode, work, esp).run())


if __name__ == "__main__":
    main()
