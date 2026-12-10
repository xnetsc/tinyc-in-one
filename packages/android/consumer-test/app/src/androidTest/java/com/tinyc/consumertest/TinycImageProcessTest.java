package com.tinyc.consumertest;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;

import android.content.Context;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.platform.app.InstrumentationRegistry;

import com.tinyc.RunStatus;
import com.tinyc.Tinyc;
import com.tinyc.TinycAssets;
import com.tinyc.TinycImage;

import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Callable;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/**
 * TinycImage run modes on device. "in-process" runs the image in
 * this process; "subprocess" hands it to the AAR's runner service
 * (android:process=":tinyc_runner") which loads and runs it in a
 * separate process of this app and reports the real termination
 * status back. Guests are built with the AAR's own compiler as
 * shared objects and loaded with the user-mode loader, the same
 * form the desktop package's image tests use.
 */
@RunWith(AndroidJUnit4.class)
public class TinycImageProcessTest {

    @Rule
    public final BoundedTestTimeout boundedTimeout = new BoundedTestTimeout();

    private Context ctx() {
        return InstrumentationRegistry.getInstrumentation().getTargetContext();
    }

    /** Compile a guest program into a shared-object image file. */
    private File buildGuest(String name, String source) throws Exception {
        TinycAssets.Paths paths = TinycAssets.init(ctx());
        File so = new File(ctx().getCacheDir(), name);
        try (Tinyc t = Tinyc.create(paths)) {
            t.setOutputType(Tinyc.OUTPUT_DLL);
            t.compileString(source);
            t.outputFile(so.getAbsolutePath());
        }
        assertTrue("guest image not written: " + so, so.length() > 0);
        return so;
    }

    @Test
    public void imageRunsInProcessAndSubprocess() throws Exception {
        File so = buildGuest("guest42.so", "int main(void) { return 42; }");
        try (TinycImage image = TinycImage.load(so.getAbsolutePath())) {
            RunStatus in = image.run("in-process", "guest");
            assertEquals("exited", in.kind);
            assertEquals(42, in.exitCode);
            RunStatus sub = image.run("subprocess", "guest");
            assertEquals("exited", sub.kind);
            assertEquals(42, sub.exitCode);
        }
    }

    @Test
    public void subprocessCrashReportsSignalAndHostSurvives() throws Exception {
        File crash = buildGuest("guestcrash.so",
                "int main(void) { *(volatile int *)0 = 1; return 0; }");
        try (TinycImage image = TinycImage.load(crash.getAbsolutePath())) {
            RunStatus st = image.run("subprocess", "guest");
            assertEquals("signaled", st.kind);
            assertEquals(11, st.signal);
        }
        // The app process is untouched by the guest's crash: a
        // fresh image still runs in-process afterwards.
        File ok = buildGuest("guestok.so", "int main(void) { return 42; }");
        try (TinycImage image = TinycImage.load(ok.getAbsolutePath())) {
            RunStatus st = image.run("in-process", "guest");
            assertEquals(42, st.exitCode);
        }
    }

    @Test
    public void subprocessExitCallReportsExitCode() throws Exception {
        File so = buildGuest("guestexit.so",
                "#include <stdlib.h>\nint main(void) { exit(5); }");
        try (TinycImage image = TinycImage.load(so.getAbsolutePath())) {
            RunStatus st = image.run("subprocess", "guest");
            assertEquals("exited", st.kind);
            assertEquals(5, st.exitCode);
        }
    }

    @Test
    public void subprocessPassesArgv() throws Exception {
        File so = buildGuest("guestargv.so",
                "static int atoi_(const char *s) {"
                + " int n = 0; while (*s >= '0' && *s <= '9')"
                + " { n = n * 10 + (*s - '0'); s++; } return n; }"
                + "int main(int argc, char **argv)"
                + " { return argc > 1 ? atoi_(argv[1]) : 0; }");
        try (TinycImage image = TinycImage.load(so.getAbsolutePath())) {
            RunStatus st = image.run("subprocess", "guest", "7");
            assertEquals("exited", st.kind);
            assertEquals(7, st.exitCode);
        }
    }

    @Test
    public void memoryImageRunsSubprocess() throws Exception {
        File so = buildGuest("guestmem.so", "int main(void) { return 42; }");
        byte[] bytes = TestFiles.readAllBytes(so);
        try (TinycImage image = TinycImage.loadMemory(bytes, "guestmem")) {
            RunStatus st = image.run("subprocess", "guest");
            assertEquals("exited", st.kind);
            assertEquals(42, st.exitCode);
        }
    }

    @Test
    public void parallelSubprocessRunsDoNotInterfere() throws Exception {
        File so = buildGuest("guestpar.so",
                "static int atoi_(const char *s) {"
                + " int n = 0; while (*s >= '0' && *s <= '9')"
                + " { n = n * 10 + (*s - '0'); s++; } return n; }"
                + "int main(int argc, char **argv)"
                + " { return argc > 1 ? atoi_(argv[1]) : 0; }");
        int[] codes = {11, 22, 33, 44};
        ExecutorService pool = Executors.newFixedThreadPool(codes.length);
        try {
            List<Future<RunStatus>> futures = new ArrayList<>();
            for (int code : codes) {
                Callable<RunStatus> job = () -> {
                    try (TinycImage image =
                                 TinycImage.load(so.getAbsolutePath())) {
                        return image.run("subprocess", "guest",
                                Integer.toString(code));
                    }
                };
                futures.add(pool.submit(job));
            }
            for (int i = 0; i < codes.length; i++) {
                RunStatus st = futures.get(i).get();
                assertEquals("exited", st.kind);
                assertEquals(codes[i], st.exitCode);
            }
        } finally {
            pool.shutdownNow();
        }
    }

    /**
     * The compiled-program surface keeps its delivered form:
     * Tinyc.runMode("subprocess") forks after compile and
     * relocation and reports the real status, including a crash
     * signal, while this process stays alive.
     */
    @Test
    public void stateRunModeSubprocessStillForks() throws Exception {
        TinycAssets.Paths paths = TinycAssets.init(ctx());
        try (Tinyc t = Tinyc.create(paths)) {
            t.setOutputType(Tinyc.OUTPUT_MEMORY);
            t.compileString("int main(void) { return 42; }");
            RunStatus st = t.runMode("subprocess", "prog");
            assertEquals("exited", st.kind);
            assertEquals(42, st.exitCode);
        }
        try (Tinyc t = Tinyc.create(paths)) {
            t.setOutputType(Tinyc.OUTPUT_MEMORY);
            t.compileString(
                    "int main(void) { *(volatile int *)0 = 1; return 0; }");
            RunStatus st = t.runMode("subprocess", "prog");
            assertEquals("signaled", st.kind);
            assertEquals(11, st.signal);
        }
    }

    @Test
    public void imageLoadRejectsNonImage() throws Exception {
        TinycAssets.init(ctx());
        File notImage = new File(ctx().getCacheDir(), "notimage.bin");
        TestFiles.writeAllBytes(notImage, "plain text".getBytes("UTF-8"));
        try {
            TinycImage.load(notImage.getAbsolutePath());
            fail("a text file must not load as an image");
        } catch (com.tinyc.TinycException expected) {
            assertTrue(expected.getMessage(),
                    expected.getMessage().contains("cannot load image"));
        }
    }
}
