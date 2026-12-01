import ctypes
import os
import signal
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import tinyc


def _native_only(test):
    return unittest.skipUnless(
        hasattr(tinyc._load(), "tcc_run_mode"),
        "run modes are exported by native builds only")(test)


class RunModeTests(unittest.TestCase):
    def _state(self, src):
        st = tinyc.State()
        st.compile_string(src)
        return st

    @_native_only
    def test_in_process_reports_exit_code(self):
        with self._state("int main(void) { return 7; }") as st:
            status = st.run_mode()
        self.assertEqual(status, tinyc.RunStatus("exited", exit_code=7))

    @_native_only
    def test_in_process_exit_call_reports_code(self):
        src = "#include <stdlib.h>\nint main(void) { exit(3); }"
        with self._state(src) as st:
            status = st.run_mode(mode="in-process")
        self.assertEqual(status.exit_code, 3)

    @_native_only
    def test_subprocess_reports_exit_code(self):
        with self._state("int main(void) { return 42; }") as st:
            status = st.run_mode(mode="subprocess")
        self.assertEqual(status, tinyc.RunStatus("exited", exit_code=42))

    @_native_only
    @unittest.skipIf(sys.platform == "win32",
                     "signal status is a POSIX waitpid report")
    def test_subprocess_crash_reports_signal(self):
        src = "int main(void) { *(volatile int*)0 = 1; return 0; }"
        with self._state(src) as st:
            status = st.run_mode(mode="subprocess")
        self.assertEqual(status.kind, "signaled")
        self.assertEqual(status.signal, signal.SIGSEGV)

    @_native_only
    def test_subprocess_with_host_symbol(self):
        # Registering a host symbol is what routes a Windows
        # subprocess run through mirror transfer (the child is this
        # host program relaunched with its own command line, the
        # handshake in an environment variable, taking over when it
        # loads the library); on POSIX the child is a fork and
        # inherits the symbol. The guest's exit code must be the
        # host function's result. The registered address here is a
        # ctypes callback trampoline, which lives outside every
        # loaded module, so on Windows the transfer refuses it by
        # name (TinyCError) instead of running - it must never
        # surface as a child that died on its command line.
        st = tinyc.State()
        try:
            st.add_symbol("host_triple", lambda a: a * 3,
                          ctypes.c_int, ctypes.c_int)
            st.compile_string(
                "extern int host_triple(int);\n"
                "int main(void) { return host_triple(14); }")
            if sys.platform == "win32":
                with self.assertRaises(tinyc.TinyCError) as cm:
                    st.run_mode(mode="subprocess")
                self.assertIn("mirror transfer", str(cm.exception))
                return
            status = st.run_mode(mode="subprocess")
        finally:
            st.close()
        self.assertEqual(status, tinyc.RunStatus("exited", exit_code=42))

    @_native_only
    def test_bad_mode_rejected(self):
        with self._state("int main(void) { return 0; }") as st:
            with self.assertRaises(tinyc.TinyCError):
                st.run_mode(mode="sideways")


@unittest.skipUnless(hasattr(tinyc._load(), "tinyc_image_load_file"),
                     "loader not exported by this build")
class LoaderTests(unittest.TestCase):
    def _build_pie(self, d, name, src):
        """Compile a loadable guest with the package's own compiler
        CLI: a -shared image on ELF hosts (its entry convention is
        an exported main), a plain executable on Windows (the PE
        loader runs its entry point, which is the CRT startup)."""
        c = os.path.join(d, name + ".c")
        out = os.path.join(d, name)
        with open(c, "w") as f:
            f.write(src)
        args = [c, "-o", out]
        if sys.platform != "win32":
            args.insert(1, "-shared")
        code, out_log = tinyc.run_cli_capture(args)
        self.assertEqual(code, 0, out_log)
        return out

    # Each native sub-step prints before it runs: a host process
    # killed inside native code dies without a traceback or an
    # assertion line, so the last progress line is the only record
    # of which sub-step killed it (CI run 46494039752, windows
    # step 23: the npm consumer died with exit 127 and no output
    # past the previous check).
    # On darwin the guest below is a Mach-O dylib (-shared on a
    # Mach-O host) and the loader only accepts ELF images on ELF
    # hosts and PE images on Windows, so these run tests are skipped
    # there; test_darwin_rejects_macho_guest pins the rejection.
    @unittest.skipIf(sys.platform == "darwin",
                     "loader accepts ELF/PE only; Mach-O guest rejected")
    def test_load_and_run_in_process(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            path = self._build_pie(
                d, "guest",
                '#include <stdio.h>\n'
                'int main(void) { printf("guest ran\\n"); return 42; }\n')
            print("  image: load_image (file)", flush=True)
            with tinyc.load_image(path) as img:
                if sys.platform != "win32":
                    # a PE executable carries no export directory
                    self.assertIsNotNone(img.symbol("main"))
                print("  image: run in-process", flush=True)
                status = img.run()
        self.assertEqual(status, tinyc.RunStatus("exited", exit_code=42))

    @unittest.skipIf(sys.platform == "darwin",
                     "loader accepts ELF/PE only; Mach-O guest rejected")
    def test_run_passes_argc_and_argv(self):
        # Regression (CI run 46566240649, windows step 25): Image.run
        # passed len(argv-array) as argc, counting the terminating
        # NULL slot, so the guest saw one phantom argument; on
        # Windows pe_build_cmdlines strlen()s that NULL entry and the
        # host faults reading address 0. The guest below reports
        # whether it received exactly argv[0] plus the one argument.
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            path = self._build_pie(
                d, "guest",
                '#include <string.h>\n'
                'int main(int argc, char **argv) {\n'
                '  return (argc == 2 && argv[1]\n'
                '          && strcmp(argv[1], "x") == 0) ? 11 : 12;\n'
                '}\n')
            print("  image: run with args", flush=True)
            with tinyc.load_image(path) as img:
                status = img.run(("x",))
        self.assertEqual(status.exit_code, 11)

    @unittest.skipIf(sys.platform == "darwin",
                     "loader accepts ELF/PE only; Mach-O guest rejected")
    def test_load_and_run_subprocess(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            path = self._build_pie(
                d, "guest", "int main(void) { return 5; }\n")
            print("  image: load_image (file)", flush=True)
            with tinyc.load_image(path) as img:
                print("  image: run subprocess", flush=True)
                status = img.run(mode="subprocess")
        self.assertEqual(status.exit_code, 5)

    @unittest.skipIf(sys.platform == "darwin",
                     "loader accepts ELF/PE only; Mach-O guest rejected")
    def test_load_memory(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            path = self._build_pie(
                d, "guest", "int main(void) { return 9; }\n")
            with open(path, "rb") as f:
                data = f.read()
            print("  image: load_image_memory + run in-process", flush=True)
            with tinyc.load_image_memory(data, "guest") as img:
                status = img.run()
        self.assertEqual(status.exit_code, 9)

    @unittest.skipIf(sys.platform == "darwin",
                     "loader accepts ELF/PE only; Mach-O guest rejected")
    def test_guest_exit_does_not_end_host(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            path = self._build_pie(
                d, "guest",
                "#include <stdlib.h>\n"
                "int main(void) { exit(6); }\n")
            print("  image: load_image (file)", flush=True)
            with tinyc.load_image(path) as img:
                print("  image: run in-process (guest calls exit)", flush=True)
                status = img.run()
        self.assertEqual(status.exit_code, 6)

    def test_rejects_non_image(self):
        with self.assertRaises(tinyc.TinyCError):
            tinyc.load_image(__file__)

    @unittest.skipUnless(sys.platform == "darwin",
                         "Mach-O rejection is a darwin-only behaviour")
    def test_darwin_rejects_macho_guest(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            path = self._build_pie(
                d, "guest", "int main(void) { return 42; }\n")
            with open(path, "rb") as f:
                data = f.read()
            with self.assertRaisesRegex(
                    tinyc.TinyCError, "Mach-O images are not supported"):
                tinyc.load_image(path)
            with self.assertRaisesRegex(
                    tinyc.TinyCError, "Mach-O images are not supported"):
                tinyc.load_image_memory(data, "guest")


if __name__ == "__main__":
    unittest.main()
