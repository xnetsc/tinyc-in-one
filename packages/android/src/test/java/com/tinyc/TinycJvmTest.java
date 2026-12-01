package com.tinyc;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.util.Arrays;

/**
 * JVM 侧纯逻辑测试：只测不依赖原生库、不依赖 android.* 的部分
 * （argv 组装、TinycIO 流适配、常量与 libtcc.h 对齐）。
 *
 * <p>运行：javac 编译 main 源码（除 TinycAssets.java）与本文件后，
 * java com.tinyc.TinycJvmTest。build.sh 的 jvm-test 模式会自动做这件事，
 * 输出留档在 test-output.txt。退出码 0 表示全部通过。</p>
 */
public final class TinycJvmTest {

    private static int passed = 0;
    private static int failed = 0;

    private static void check(String name, boolean cond) {
        if (cond) {
            passed++;
            System.out.println("PASS " + name);
        } else {
            failed++;
            System.out.println("FAIL " + name);
        }
    }

    public static void main(String[] argv) throws Exception {
        testArgsForMain();
        testArgsForRun();
        testRequireNoNulls();
        testIoOfStreams();
        testIoNull();
        testConstants();
        testRunStatus();
        testRunnerRequestCodec();
        testRunnerDispatch();

        System.out.println("----");
        System.out.println("passed=" + passed + " failed=" + failed);
        if (failed > 0) {
            System.exit(1);
        }
    }

    private static void testArgsForMain() {
        String[] r = TinycArgs.forMain("/data/app/lib/libtinyc.so",
                new String[]{"-o", "a.o", "a.c"});
        check("forMain inserts kernel path as argv[0]",
                r.length == 4 && "/data/app/lib/libtinyc.so".equals(r[0])
                        && "-o".equals(r[1]) && "a.o".equals(r[2]) && "a.c".equals(r[3]));

        String[] empty = TinycArgs.forMain("/k/libtinyc.so", null);
        check("forMain with null user args yields just argv[0]",
                empty.length == 1 && "/k/libtinyc.so".equals(empty[0]));

        String[] fallback = TinycArgs.forMain(null, new String[]{"--version"});
        check("forMain with null kernel path falls back to \"tinyc\"",
                fallback.length == 2 && "tinyc".equals(fallback[0])
                        && "--version".equals(fallback[1]));
    }

    private static void testArgsForRun() {
        String[] r = TinycArgs.forRun("prog", new String[]{"x", "y"});
        check("forRun keeps program name as argv[0]",
                Arrays.equals(r, new String[]{"prog", "x", "y"}));
        String[] dflt = TinycArgs.forRun(null, null);
        check("forRun defaults program name to a.out",
                dflt.length == 1 && "a.out".equals(dflt[0]));
    }

    private static void testRequireNoNulls() {
        boolean threw = false;
        try {
            TinycArgs.requireNoNulls(new String[]{"a", null});
        } catch (IllegalArgumentException e) {
            threw = true;
        }
        check("requireNoNulls rejects null elements", threw);
        TinycArgs.requireNoNulls(new String[]{"a", "b"});
        check("requireNoNulls accepts clean argv", true);
    }

    private static void testIoOfStreams() throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        ByteArrayOutputStream err = new ByteArrayOutputStream();
        ByteArrayInputStream in = new ByteArrayInputStream(new byte[]{10, 20, 30});
        TinycIO io = TinycIO.of(out, err, in);

        byte[] hello = "hello".getBytes("UTF-8");
        int n = io.writeOut(hello);
        check("io.writeOut returns byte count", n == hello.length);
        check("io.writeOut lands in out stream",
                "hello".equals(out.toString("UTF-8")));

        byte[] bad = "bad".getBytes("UTF-8");
        io.writeErr(bad);
        check("io.writeErr lands in err stream", "bad".equals(err.toString("UTF-8")));

        byte[] buf = new byte[8];
        int rn = io.readIn(buf);
        check("io.readIn reads available bytes",
                rn == 3 && buf[0] == 10 && buf[1] == 20 && buf[2] == 30);
        int eof = io.readIn(buf);
        check("io.readIn returns 0 at EOF (not -1)", eof == 0);
    }

    private static void testIoNull() throws Exception {
        TinycIO io = TinycIO.nullIO();
        check("nullIO.writeOut consumes", io.writeOut(new byte[]{1, 2}) == 2);
        check("nullIO.writeErr consumes", io.writeErr(new byte[]{1}) == 1);
        check("nullIO.readIn is EOF", io.readIn(new byte[4]) == 0);
        io.flush();
        check("nullIO.flush is a no-op", true);
    }

    private static void testConstants() {
        // 与 vendor libtcc.h 的 TCC_OUTPUT_* 逐个对齐
        check("OUTPUT_MEMORY == 1", Tinyc.OUTPUT_MEMORY == 1);
        check("OUTPUT_EXE == 2", Tinyc.OUTPUT_EXE == 2);
        check("OUTPUT_OBJ == 3", Tinyc.OUTPUT_OBJ == 3);
        check("OUTPUT_DLL == 4", Tinyc.OUTPUT_DLL == 4);
        check("OUTPUT_PREPROCESS == 5", Tinyc.OUTPUT_PREPROCESS == 5);
    }

    private static void testRunStatus() {
        // 与 vendor libtcc.h 的 TCC_RUN_* 对齐
        check("RUN IN_PROCESS == 0", RunStatus.IN_PROCESS == 0);
        check("RUN SUBPROCESS == 1", RunStatus.SUBPROCESS == 1);
        check("parseMode default is in-process",
                RunStatus.parseMode(null) == RunStatus.IN_PROCESS);
        check("parseMode subprocess",
                RunStatus.parseMode("subprocess") == RunStatus.SUBPROCESS);
        boolean threw = false;
        try {
            RunStatus.parseMode("sideways");
        } catch (TinycException e) {
            threw = e.getMessage().contains("unknown run mode");
        }
        check("parseMode rejects unknown modes by name", threw);
        // JNI 打包：高 32 位 kind、低 32 位退出码/信号
        RunStatus exited = RunStatus.decode(42L);
        check("decode exited", exited.kind.equals("exited")
                && exited.exitCode == 42 && exited.signal == 0);
        RunStatus signaled = RunStatus.decode((1L << 32) | 11L);
        check("decode signaled", signaled.kind.equals("signaled")
                && signaled.signal == 11);
    }

    // ---- 映像 runner 交接层（TinycRunner，纯逻辑） ----

    private static void testRunnerRequestCodec() throws Exception {
        String[] argv = {"guest", "a b", "line1\nline2", "", "参数-✓"};
        TinycRunner.Request req = new TinycRunner.Request(
                "x86_64-linux-android", "/data/data/x/files/guest.so", argv);
        ByteArrayOutputStream bos = new ByteArrayOutputStream();
        TinycRunner.writeRequest(bos, req);
        TinycRunner.Request back = TinycRunner.readRequest(
                new ByteArrayInputStream(bos.toByteArray()));
        check("runner request codec round-trips triple and path",
                back.targetTriple.equals("x86_64-linux-android")
                        && back.imagePath.equals("/data/data/x/files/guest.so"));
        check("runner request codec round-trips argv verbatim",
                Arrays.equals(back.argv, argv));

        TinycRunner.Request empty = new TinycRunner.Request(
                "aarch64-linux-android", "/p", new String[0]);
        ByteArrayOutputStream bos2 = new ByteArrayOutputStream();
        TinycRunner.writeRequest(bos2, empty);
        TinycRunner.Request back2 = TinycRunner.readRequest(
                new ByteArrayInputStream(bos2.toByteArray()));
        check("runner request codec round-trips empty argv",
                back2.argv.length == 0);

        boolean threw = false;
        try {
            TinycRunner.readRequest(new ByteArrayInputStream(
                    "not a request".getBytes("UTF-8")));
        } catch (java.io.IOException e) {
            threw = true;
        }
        check("runner request codec rejects a bad magic", threw);

        check("handoff dir names are unique",
                !TinycRunner.newHandoffDirName()
                        .equals(TinycRunner.newHandoffDirName()));
    }

    private static void testRunnerDispatch() {
        // 无 Bridge（未注册 Context）：指名报错，不许静默降级。
        TinycRunner.installBridge(null);
        check("runner has no bridge before install", !TinycRunner.hasBridge());
        boolean threw = false;
        try {
            TinycRunner.runImageSubprocess(
                    "x86_64-linux-android", "/p/guest.so", null,
                    new String[]{"guest"});
        } catch (TinycException e) {
            threw = e.getMessage().contains("TinycAssets.init");
        }
        check("subprocess image run without a Context fails by name", threw);

        // 假 Bridge：验证分发把来源与 argv 原样送过去、状态原样带回。
        String[][] seen = new String[2][];
        byte[][] seenBytes = new byte[1][];
        TinycRunner.installBridge((triple, path, bytes, argv) -> {
            seen[0] = new String[]{triple, path};
            seen[1] = argv;
            seenBytes[0] = bytes;
            return RunStatus.decode(42L);
        });
        RunStatus st = TinycRunner.runImageSubprocess(
                "x86_64-linux-android", "/p/guest.so", null,
                new String[]{"guest", "7"});
        check("file-backed dispatch passes path and argv to the bridge",
                st.exitCode == 42
                        && "x86_64-linux-android".equals(seen[0][0])
                        && "/p/guest.so".equals(seen[0][1])
                        && seenBytes[0] == null
                        && Arrays.equals(seen[1], new String[]{"guest", "7"}));

        byte[] payload = {1, 2, 3};
        RunStatus st2 = TinycRunner.runImageSubprocess(
                "x86_64-linux-android", null, payload, new String[]{"guest"});
        check("memory-backed dispatch passes bytes and no path",
                st2.exitCode == 42 && seen[0][1] == null
                        && Arrays.equals(seenBytes[0], payload));

        boolean iae = false;
        try {
            TinycRunner.runImageSubprocess(
                    "x86_64-linux-android", null, null, new String[]{"guest"});
        } catch (IllegalArgumentException e) {
            iae = true;
        }
        check("dispatch rejects a source with neither path nor bytes", iae);

        // 复原：本进程后续代码不应看到测试装的假 Bridge。
        TinycRunner.installBridge(null);
    }
}
