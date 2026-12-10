package com.tinyc.consumertest;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import android.content.Context;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import com.tinyc.Tinyc;
import com.tinyc.TinycAssets;

import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.File;

/**
 * AAR cross-target test: for each of the ten non-android targets,
 * compile a hello program that includes a system header (which
 * exercises the staged sysroot) and check the output file's format
 * magic for that target's machine.
 *
 * <p>Output type per target (the link-time reality on the device):
 * the linux-gnu targets compile to object only, because linking a
 * hosted executable needs the target's runtime libc.so.6 and the
 * device has no glibc runtime; their ELF objects carry the target's
 * e_machine. The darwin and win32 targets link a full executable
 * (darwin via the bundled .tbd stubs, win32 via msvcrt.dll), so
 * their Mach-O / PE magic is checked. wasm32 links a module with
 * -nostdlib (it has no crt objects; its libc is host-provided
 * imports); executable output is a dylink unit envelope, so its
 * registry prelude and manifest are checked. The none targets
 * compile a freestanding hello (their sysroot carries no stdio.h)
 * to object only, like the linux-gnu targets, and their ELF
 * objects carry the target's e_machine. TCC writes ELF objects
 * for every target (ELF_OBJ_ONLY), so -c cannot tell win32 or
 * darwin apart from the same-CPU linux-gnu target.</p>
 *
 * <p>One target per process: the JNI layer loads exactly one target's
 * .so per process (see TinycNative.ensureLoaded), so each test method
 * runs in its own instrumentation process. This module therefore uses
 * the AndroidX Test Orchestrator (see app/build.gradle); without it
 * the methods would share one process and the second target load
 * would throw IllegalStateException.</p>
 */
@RunWith(AndroidJUnit4.class)
public class TinycCrossTargetTest {

    @Rule
    public final BoundedTestTimeout boundedTimeout = new BoundedTestTimeout();

    private Context ctx() {
        return InstrumentationRegistry.getInstrumentation().getTargetContext();
    }

    static {
        // 轮 212：交叉目标的组件从组件基址获取。CI 把组件目录推到
        // 设备上并以 instrumentation 参数 tinycComponentBaseUrl
        // 传入（file:///data/local/tmp/tinyc-components 形式）；
        // TinycComponents 读系统属性 tinyc.component.base.url。
        String base = InstrumentationRegistry.getArguments()
                .getString("tinycComponentBaseUrl");
        if (base != null && !base.trim().isEmpty()) {
            System.setProperty("tinyc.component.base.url", base);
        }
    }

    private static final String HELLO =
            "#include <stdio.h>\n"
            + "int main(void) { printf(\"hi\\n\"); return 0; }\n";

    /** Freestanding hello for the none targets (no stdio.h in
     * their sysroot; stdint.h is the staged system header). */
    private static final String FLAT_HELLO =
            "#include <stdint.h>\n"
            + "int main(void) { return (int)sizeof(uint64_t); }\n";

    private byte[] compileFlatHello(String triple, String name)
            throws Exception {
        TinycAssets.Paths paths = TinycAssets.init(ctx(), triple);
        assertTrue(paths.toolchainDir.isDirectory());
        assertTrue(paths.sysrootDir.isDirectory());
        File out = new File(ctx().getCacheDir(), name);
        try (Tinyc t = Tinyc.create(paths)) {
            t.setOutputType(Tinyc.OUTPUT_OBJ);
            t.compileString(FLAT_HELLO);
            t.outputFile(out.getAbsolutePath());
        }
        byte[] b = TestFiles.readAllBytes(out);
        assertTrue("empty output for " + triple, b.length > 20);
        return b;
    }

    private byte[] compileHello(String triple, int outputType, String options,
                                String name) throws Exception {
        TinycAssets.Paths paths = TinycAssets.init(ctx(), triple);
        assertTrue(paths.toolchainDir.isDirectory());
        assertTrue(paths.sysrootDir.isDirectory());
        File out = new File(ctx().getCacheDir(), name);
        try (Tinyc t = Tinyc.create(paths)) {
            if (options != null) {
                t.setOptions(options);
            }
            t.setOutputType(outputType);
            t.compileString(HELLO);
            t.outputFile(out.getAbsolutePath());
        }
        byte[] b = TestFiles.readAllBytes(out);
        assertTrue("empty output for " + triple, b.length > 20);
        return b;
    }

    /** ELF magic + e_machine (little-endian u16 at offset 18). */
    private static void assertElfMachine(byte[] b, int machine, String triple) {
        assertEquals(0x7f, b[0] & 0xff);
        assertEquals('E', b[1]);
        assertEquals('L', b[2]);
        assertEquals('F', b[3]);
        int got = (b[18] & 0xff) | ((b[19] & 0xff) << 8);
        assertEquals("unexpected e_machine for " + triple, machine, got);
    }

    @Test
    public void compileX86_64LinuxGnuHello() throws Exception {
        assertElfMachine(compileHello("x86_64-linux-gnu", Tinyc.OUTPUT_OBJ, null,
                "hello-x86_64-linux-gnu.o"), 62, "x86_64-linux-gnu");
    }

    @Test
    public void compileAarch64LinuxGnuHello() throws Exception {
        assertElfMachine(compileHello("aarch64-linux-gnu", Tinyc.OUTPUT_OBJ, null,
                "hello-aarch64-linux-gnu.o"), 183, "aarch64-linux-gnu");
    }

    @Test
    public void compileRiscv64LinuxGnuHello() throws Exception {
        assertElfMachine(compileHello("riscv64-linux-gnu", Tinyc.OUTPUT_OBJ, null,
                "hello-riscv64-linux-gnu.o"), 243, "riscv64-linux-gnu");
    }

    @Test
    public void compileX86_64NoneHello() throws Exception {
        assertElfMachine(compileFlatHello("x86_64-none",
                "hello-x86_64-none.o"), 62, "x86_64-none");
    }

    @Test
    public void compileAarch64NoneHello() throws Exception {
        assertElfMachine(compileFlatHello("aarch64-none",
                "hello-aarch64-none.o"), 183, "aarch64-none");
    }

    @Test
    public void compileRiscv64NoneHello() throws Exception {
        assertElfMachine(compileFlatHello("riscv64-none",
                "hello-riscv64-none.o"), 243, "riscv64-none");
    }

    @Test
    public void compileWin32Hello() throws Exception {
        byte[] b = compileHello("x86_64-w64-mingw32", Tinyc.OUTPUT_EXE, null,
                "hello-win32.exe");
        // PE executable: the "MZ" magic.
        assertEquals(0x4d, b[0] & 0xff);
        assertEquals(0x5a, b[1] & 0xff);
    }

    @Test
    public void compileArm64DarwinHello() throws Exception {
        byte[] b = compileHello("arm64-apple-darwin", Tinyc.OUTPUT_EXE, null,
                "hello-arm64-darwin");
        // Mach-O 64-bit magic 0xfeedfacf, little-endian.
        assertEquals(0xcf, b[0] & 0xff);
        assertEquals(0xfa, b[1] & 0xff);
        assertEquals(0xed, b[2] & 0xff);
        assertEquals(0xfe, b[3] & 0xff);
    }

    @Test
    public void compileX86_64DarwinHello() throws Exception {
        byte[] b = compileHello("x86_64-apple-darwin", Tinyc.OUTPUT_EXE, null,
                "hello-x86_64-darwin");
        assertEquals(0xcf, b[0] & 0xff);
        assertEquals(0xfa, b[1] & 0xff);
        assertEquals(0xed, b[2] & 0xff);
        assertEquals(0xfe, b[3] & 0xff);
    }

    @Test
    public void compileWasm32Hello() throws Exception {
        byte[] b = compileHello("wasm32-wasi", Tinyc.OUTPUT_EXE, "-nostdlib",
                "hello-wasm32.wasm");
        // Executable output is a dylink unit envelope: the file
        // opens with the registry prelude and its manifest
        // carries flavor 1 (main) and the exe attribute.
        String text = new String(b, "UTF-8");
        assertTrue("wasm32 output is not a dylink unit envelope",
                text.startsWith("globalThis.__TINYC_DYLINK_REGISTRY__"));
        assertTrue("wasm32 unit manifest lacks flavor 1",
                text.contains("\"flavor\":1"));
        assertTrue("wasm32 unit manifest lacks the exe attribute",
                text.contains("\"exe\":1"));
    }
}
