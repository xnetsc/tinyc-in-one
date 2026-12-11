package com.tinyc.consumertest;

import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import com.tinyc.Tinyc;
import com.tinyc.TinycAssets;

import org.junit.Assume;
import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.File;
import java.io.OutputStream;

/**
 * Matrix probe production for the android host row.
 *
 * <p>Every other host row compiles the standard matrix probe
 * (tests/probe/probe.c) for all 12 targets in its CI producer job,
 * and the probe-exec jobs execute each product on its target
 * platform, asserting the output. This class is the android
 * row's producer: it compiles the same probe source with the
 * AAR's compiler bodies on the device and publishes each product
 * under its matrix file name (probe-&lt;host&gt;-&lt;triple&gt;,
 * the naming tests/probe/build_probes.sh uses). The CI emulator
 * step then stages the products out of the device with
 * tests/probe/stage_android_probes.sh, and they are executed
 * like every other row's: the two android columns in the
 * emulator (adb) and under qemu with the genuine Bionic
 * runtime, the win32 and darwin columns on their platforms, and
 * the wasm32 column in the browser package's runtime.</p>
 *
 * <p>Products are published to the public Downloads collection,
 * not to app storage: the module runs under the AndroidX Test
 * Orchestrator with clearPackageData, which clears the app's
 * data between test methods, so a product written to the cache
 * or files directory by one method would be gone before the
 * staging step runs. Entries the app creates in Downloads are
 * shared storage, not app data, and survive the clearing.
 * Publishing through MediaStore needs API 29+; on older levels
 * the methods are skipped (the CI emulator runs API 30, and the
 * staging step fails the job if an expected product is
 * missing, so a skip cannot pass unnoticed there).</p>
 *
 * <p>There are no linux-gnu methods: linking a hosted linux-gnu
 * executable needs the target's runtime libc.so.6, which the
 * device does not carry - the same rule
 * tests/probe/build_probes.sh documents for every non-Linux
 * host. TinycCrossTargetTest covers those targets' on-device
 * compilation to ELF objects.</p>
 *
 * <p>The none targets have no libc for the standard probe:
 * their methods compile the freestanding probe (mirrors
 * tests/flat/flat1.c) to a flat image, named *.bin, as in
 * tests/probe/build_probes.sh.</p>
 *
 * <p>One target per method: the JNI layer loads exactly one
 * target's .so per process (see TinycNative.ensureLoaded), and
 * the Orchestrator runs each method in its own process (see
 * app/build.gradle).</p>
 */
@RunWith(AndroidJUnit4.class)
public class TinycProbeExecTest {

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

    /** The standard matrix probe; mirrors tests/probe/probe.c. */
    private static final String PROBE =
            "#include <stdio.h>\n"
            + "\n"
            + "int main(void)\n"
            + "{\n"
            + "    int s = 0;\n"
            + "    int i;\n"
            + "    for (i = 1; i <= 10; i++)\n"
            + "        s += i;\n"
            + "    printf(\"tinyc-probe %d\\n\", s);\n"
            + "    return 0;\n"
            + "}\n";

    /** The freestanding matrix probe for the none targets;
     * mirrors tests/flat/flat1.c (returns 361 when run). */
    private static final String FLAT_PROBE =
            "#include <stdint.h>\n"
            + "#include <limits.h>\n"
            + "\n"
            + "static int data_v = 41;\n"
            + "static int bss_v;\n"
            + "static long big_bss[64];\n"
            + "volatile long divisor = 97;\n"
            + "\n"
            + "int main(void)\n"
            + "{\n"
            + "    long q = 1000000007L / divisor;\n"
            + "    long r = 1000000007L % divisor;\n"
            + "    bss_v += 1;\n"
            + "    big_bss[63] = q + r;\n"
            + "    if (CHAR_BIT != 8 || INT32_MAX != 2147483647\n"
            + "        || UINT64_MAX != 18446744073709551615UL\n"
            + "        || sizeof(intptr_t) != 8 || sizeof(void *) != 8)\n"
            + "        return 5000;\n"
            + "    return (int)(data_v + bss_v + big_bss[63] % 1000);\n"
            + "}\n";

    /** Matrix host label for this device, e.g. android-x86_64. */
    private static String hostLabel() {
        String abi = TinycAssets.tripleForCurrentAbi();
        return "android-" + abi.substring(0, abi.indexOf('-'));
    }

    private void produce(String triple, String options, String fileName)
            throws Exception {
        TinycAssets.Paths paths = TinycAssets.init(ctx(), triple);
        assertTrue(paths.toolchainDir.isDirectory());
        assertTrue(paths.sysrootDir.isDirectory());
        File out = new File(ctx().getCacheDir(), fileName);
        try (Tinyc t = Tinyc.create(paths)) {
            if (options != null) {
                t.setOptions(options);
            }
            t.setOutputType(Tinyc.OUTPUT_EXE);
            t.compileString(PROBE);
            t.outputFile(out.getAbsolutePath());
        }
        byte[] b = TestFiles.readAllBytes(out);
        assertTrue("empty probe product for " + triple, b.length > 20);
        publish(b, fileName);
    }

    /** Write one product into the public Downloads collection. */
    private void publish(byte[] bytes, String fileName) throws Exception {
        Assume.assumeTrue("staging probe products in Downloads needs API 29+",
                Build.VERSION.SDK_INT >= 29);
        ContentResolver resolver = ctx().getContentResolver();
        // Drop a stale entry from an earlier run on this device,
        // so the display name stays the exact matrix file name.
        try {
            resolver.delete(MediaStore.Downloads.EXTERNAL_CONTENT_URI,
                    MediaStore.Downloads.DISPLAY_NAME + "=?",
                    new String[]{fileName});
        } catch (Exception ignored) {
            // Best effort only; a fresh emulator has no stale entry.
        }
        ContentValues values = new ContentValues();
        values.put(MediaStore.Downloads.DISPLAY_NAME, fileName);
        values.put(MediaStore.Downloads.MIME_TYPE, "application/octet-stream");
        values.put(MediaStore.Downloads.RELATIVE_PATH,
                Environment.DIRECTORY_DOWNLOADS);
        Uri uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI,
                values);
        assertNotNull("MediaStore insert failed for " + fileName, uri);
        try (OutputStream os = resolver.openOutputStream(uri)) {
            assertNotNull("MediaStore openOutputStream failed for " + fileName,
                    os);
            os.write(bytes);
        }
    }

    @Test
    public void probeX86_64LinuxAndroid() throws Exception {
        produce("x86_64-linux-android", null,
                "probe-" + hostLabel() + "-x86_64-linux-android");
    }

    @Test
    public void probeAarch64LinuxAndroid() throws Exception {
        produce("aarch64-linux-android", null,
                "probe-" + hostLabel() + "-aarch64-linux-android");
    }

    @Test
    public void probeWin32() throws Exception {
        produce("x86_64-w64-mingw32", null,
                "probe-" + hostLabel() + "-x86_64-w64-mingw32.exe");
    }

    @Test
    public void probeArm64Darwin() throws Exception {
        produce("arm64-apple-darwin", null,
                "probe-" + hostLabel() + "-arm64-apple-darwin");
    }

    @Test
    public void probeX86_64Darwin() throws Exception {
        produce("x86_64-apple-darwin", null,
                "probe-" + hostLabel() + "-x86_64-apple-darwin");
    }

    @Test
    public void probeWasm32() throws Exception {
        produce("wasm32-wasi", "-nostdlib",
                "probe-" + hostLabel() + "-wasm32-wasi.wasm");
    }

    private void produceFlat(String triple, String fileName)
            throws Exception {
        TinycAssets.Paths paths = TinycAssets.init(ctx(), triple);
        assertTrue(paths.toolchainDir.isDirectory());
        assertTrue(paths.sysrootDir.isDirectory());
        File out = new File(ctx().getCacheDir(), fileName);
        try (Tinyc t = Tinyc.create(paths)) {
            t.setOutputType(Tinyc.OUTPUT_EXE);
            t.compileString(FLAT_PROBE);
            t.outputFile(out.getAbsolutePath());
        }
        byte[] b = TestFiles.readAllBytes(out);
        assertTrue("empty flat probe product for " + triple, b.length > 20);
        publish(b, fileName);
    }

    @Test
    public void probeX86_64None() throws Exception {
        produceFlat("x86_64-none",
                "probe-" + hostLabel() + "-x86_64-none.bin");
    }

    @Test
    public void probeAarch64None() throws Exception {
        produceFlat("aarch64-none",
                "probe-" + hostLabel() + "-aarch64-none.bin");
    }

    @Test
    public void probeRiscv64None() throws Exception {
        produceFlat("riscv64-none",
                "probe-" + hostLabel() + "-riscv64-none.bin");
    }
}
