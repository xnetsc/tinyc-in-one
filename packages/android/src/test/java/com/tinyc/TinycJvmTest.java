package com.tinyc;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.zip.GZIPOutputStream;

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
        testComponentsManifestParse();
        testComponentsFetchAndMap();
        testComponentsMapWin32();
        testSvcImgProvider();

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

    // ------------------------------------------------------------ 组件（轮 212）

    private static String sha256Hex(byte[] data) throws Exception {
        byte[] d = MessageDigest.getInstance("SHA-256").digest(data);
        StringBuilder sb = new StringBuilder();
        for (byte b : d) {
            sb.append(String.format("%02x", b));
        }
        return sb.toString();
    }

    /** 最小 ustar 写入器（测试夹具用）：条目名都短于 100 字节，不需要长名扩展。 */
    private static byte[] tarGz(Map<String, byte[]> entries) throws Exception {
        ByteArrayOutputStream raw = new ByteArrayOutputStream();
        for (Map.Entry<String, byte[]> e : entries.entrySet()) {
            byte[] data = e.getValue();
            byte[] header = new byte[512];
            byte[] name = e.getKey().getBytes("UTF-8");
            System.arraycopy(name, 0, header, 0, name.length);
            putOctal(header, 100, 8, 0644);
            putOctal(header, 108, 8, 0);
            putOctal(header, 116, 8, 0);
            putOctal(header, 124, 12, data.length);
            putOctal(header, 136, 12, 0);
            Arrays.fill(header, 148, 156, (byte) ' ');
            header[156] = '0';
            System.arraycopy("ustar\0".getBytes("UTF-8"), 0, header, 257, 6);
            System.arraycopy("00".getBytes("UTF-8"), 0, header, 263, 2);
            int sum = 0;
            for (byte b : header) {
                sum += b & 0xFF;
            }
            String chk = String.format("%06o", sum);
            System.arraycopy(chk.getBytes("UTF-8"), 0, header, 148, 6);
            header[154] = 0;
            header[155] = ' ';
            raw.write(header);
            raw.write(data);
            int pad = (512 - data.length % 512) % 512;
            raw.write(new byte[pad]);
        }
        raw.write(new byte[1024]);
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        try (GZIPOutputStream gz = new GZIPOutputStream(out)) {
            gz.write(raw.toByteArray());
        }
        return out.toByteArray();
    }

    private static void putOctal(byte[] buf, int off, int len, long value) {
        String s = String.format("%0" + (len - 1) + "o", value);
        byte[] bytes = s.getBytes(java.nio.charset.StandardCharsets.UTF_8);
        System.arraycopy(bytes, 0, buf, off, len - 1);
        buf[off + len - 1] = 0;
    }

    private static Map<String, byte[]> fixtureSysroot() {
        Map<String, byte[]> m = new LinkedHashMap<>();
        String p = "sysroot/x86_64-linux-gnu/";
        m.put(p + "include/libtcc.h", "libtcc.h".getBytes());
        m.put(p + "include/tinyc_io.h", "tinyc_io.h".getBytes());
        m.put(p + "lib/tcc/libtcc1.a", "libtcc1".getBytes());
        m.put(p + "lib/tcc/include/tccdefs.h", "tccdefs".getBytes());
        m.put(p + "lib/tcc/include/stdarg.h", "stdarg".getBytes());
        m.put(p + "lib/tcc/include-libc/stdio.h", "stdio".getBytes());
        m.put(p + "lib/tcc/libc/crt1.o", "crt1".getBytes());
        m.put(p + "lib/tcc/libc/crti.o", "crti".getBytes());
        m.put(p + "lib/tcc/libc/crtn.o", "crtn".getBytes());
        return m;
    }

    /** 在 mirror 目录里放两个组件归档，返回与之配套的清单 JSON。 */
    private static String fixtureMirror(File mirror, boolean tamperSysroot)
            throws Exception {
        mirror.mkdirs();
        byte[] sysrootOrig = tarGz(fixtureSysroot());
        String sysrootSha = sha256Hex(sysrootOrig);
        byte[] sysroot = sysrootOrig;
        if (tamperSysroot) {
            sysroot = sysrootOrig.clone();
            sysroot[100] ^= 0xFF;
        }
        Map<String, byte[]> compEntries = new LinkedHashMap<>();
        compEntries.put("libtinyc-x86_64_linux_gnu.so", "fake-so".getBytes());
        byte[] comp = tarGz(compEntries);
        File sysFile = new File(mirror,
                "tinyc-sysroot-x86_64-linux-gnu-0.5.21.tar.gz");
        File compFile = new File(mirror,
                "tinyc-comp-aarch64-linux-android-x86_64-linux-gnu-0.5.21.tar.gz");
        Files.write(sysFile.toPath(), sysroot);
        Files.write(compFile.toPath(), comp);
        return "{\"components\": {\"version\": \"0.5.21\", \"baseUrl\": \""
                + mirror.toURI().toURL() + "\", \"items\": ["
                + "{\"name\": \"sysroot-x86_64-linux-gnu\", \"kind\": \"sysroot\", "
                + "\"target\": \"x86_64-linux-gnu\", \"file\": \"" + sysFile.getName()
                + "\", \"sha256\": \"" + sysrootSha
                + "\", \"size\": 1}, "
                + "{\"name\": \"comp-aarch64-linux-android-x86_64-linux-gnu\", "
                + "\"kind\": \"compiler\", \"host\": \"aarch64-linux-android\", "
                + "\"target\": \"x86_64-linux-gnu\", \"file\": \"" + compFile.getName()
                + "\", \"sha256\": \"" + sha256Hex(comp) + "\", \"size\": 1}"
                + "]}}";
    }

    private static void testComponentsManifestParse() throws Exception {
        File mirror = Files.createTempDirectory("tinyc-comp-parse").toFile();
        String json = fixtureMirror(mirror, false);
        TinycComponents.Manifest mf = TinycComponents.parseManifest(json);
        check("components manifest: version and baseUrl parsed",
                "0.5.21".equals(mf.version)
                        && mf.baseUrl != null && mf.baseUrl.contains("tinyc-comp-parse"));
        TinycComponents.Item sys = mf.item("sysroot-x86_64-linux-gnu");
        check("components manifest: sysroot item fields",
                sys != null && "sysroot".equals(sys.kind)
                        && "x86_64-linux-gnu".equals(sys.target)
                        && sys.host == null && sys.sha256.length() == 64);
        TinycComponents.Item comp =
                mf.item("comp-aarch64-linux-android-x86_64-linux-gnu");
        check("components manifest: compiler item fields",
                comp != null && "compiler".equals(comp.kind)
                        && "aarch64-linux-android".equals(comp.host));
    }

    private static void testComponentsFetchAndMap() throws Exception {
        File base = Files.createTempDirectory("tinyc-comp-fetch").toFile();
        File mirror = new File(base, "mirror");
        String json = fixtureMirror(mirror, false);
        TinycComponents.Manifest mf = TinycComponents.parseManifest(json);
        File cacheBase = new File(base, "cache");
        File work = new File(base, "work");

        File[] dirs = TinycComponents.mapTarget(
                mf, cacheBase, "x86_64-linux-gnu", work);
        check("components map: toolchain lib carries libtcc1.a and crt objects",
                new File(dirs[0], "lib/libtcc1.a").isFile()
                        && new File(dirs[0], "lib/crt1.o").isFile()
                        && new File(dirs[0], "lib/crtn.o").isFile());
        check("components map: toolchain include carries the builtin headers",
                new File(dirs[0], "include/tccdefs.h").isFile()
                        && new File(dirs[0], "include/stdarg.h").isFile());
        check("components map: sysroot carries family headers, embedder headers, libc",
                new File(dirs[1], "include/stdio.h").isFile()
                        && new File(dirs[1], "include/libtcc.h").isFile()
                        && new File(dirs[1], "include/tinyc_io.h").isFile()
                        && new File(dirs[1], "lib/crt1.o").isFile());

        File so = TinycComponents.ensureCompilerSo(
                mf, cacheBase, "aarch64-linux-android", "x86_64-linux-gnu");
        check("components fetch: compiler .so extracted with its bytes",
                so.isFile() && "fake-so".equals(Files.readString(so.toPath())));

        // 镜像撤掉后二次映射纯走标记，不再访问基址。
        for (File f : mirror.listFiles()) {
            f.delete();
        }
        File work2 = new File(base, "work2");
        File[] dirs2 = TinycComponents.mapTarget(
                mf, cacheBase, "x86_64-linux-gnu", work2);
        check("components map: second work root still maps from the cache",
                new File(dirs2[0], "lib/libtcc1.a").isFile());
        File[] again = TinycComponents.mapTarget(
                mf, cacheBase, "x86_64-linux-gnu", work);
        check("components map: mapped work root is reused by marker",
                again[0].equals(dirs[0]) && again[1].equals(dirs[1]));

        // 篡改归档：新缓存下获取必须被 sha256 拒并点名。
        File base2 = Files.createTempDirectory("tinyc-comp-tamper").toFile();
        String badJson = fixtureMirror(new File(base2, "mirror"), true);
        TinycComponents.Manifest badMf = TinycComponents.parseManifest(badJson);
        String msg = null;
        try {
            TinycComponents.mapTarget(badMf, new File(base2, "cache"),
                    "x86_64-linux-gnu", new File(base2, "work"));
        } catch (IOException e) {
            msg = e.getMessage();
        }
        check("components fetch: tampered archive rejected by name with manual steps",
                msg != null && msg.contains("sha256 mismatch")
                        && msg.contains("sysroot-x86_64-linux-gnu")
                        && msg.contains("To install it manually"));

        // 基址不可达：报错点名组件、URL 与手动步骤。
        String deadJson = json.replace(mirror.toURI().toURL().toString(),
                "file:///nonexistent-tinyc-mirror/");
        TinycComponents.Manifest deadMf = TinycComponents.parseManifest(deadJson);
        String deadMsg = null;
        try {
            TinycComponents.ensureCompilerSo(deadMf, new File(base, "cache2"),
                    "aarch64-linux-android", "x86_64-linux-gnu");
        } catch (IOException e) {
            deadMsg = e.getMessage();
        }
        check("components fetch: unreachable base names component, URL, manual steps",
                deadMsg != null
                        && deadMsg.contains("comp-aarch64-linux-android-x86_64-linux-gnu")
                        && deadMsg.contains("file:///nonexistent-tinyc-mirror/")
                        && deadMsg.contains("To install it manually"));
    }

    /* 轮 222：win32 的组件布局与 ELF 家族不同，libtcc1.a 在
     * lib/tcc/win32/lib/ 里（与单源 dist 及组件归档一致），不在
     * lib/tcc/ 顶层。夹具按真实组件归档的布局造，映射必须把
     * libtcc1.a 落进 toolchain/lib；旧实现按顶层路径取，设备上
     * 第一步就报 component sysroot is missing。 */
    private static void testComponentsMapWin32() throws Exception {
        File base = Files.createTempDirectory("tinyc-comp-win32").toFile();
        File mirror = new File(base, "mirror");
        mirror.mkdirs();
        Map<String, byte[]> m = new LinkedHashMap<>();
        String p = "sysroot/x86_64-w64-mingw32/";
        m.put(p + "include/libtcc.h", "libtcc.h".getBytes());
        m.put(p + "include/tinyc_io.h", "tinyc_io.h".getBytes());
        m.put(p + "lib/tcc/win32/include/win.h", "win.h".getBytes());
        m.put(p + "lib/tcc/win32/lib/libtcc1.a", "libtcc1".getBytes());
        m.put(p + "lib/tcc/win32/lib/kernel32.def", "def".getBytes());
        byte[] sysroot = tarGz(m);
        File sysFile = new File(mirror,
                "tinyc-sysroot-x86_64-w64-mingw32-0.5.21.tar.gz");
        Files.write(sysFile.toPath(), sysroot);
        String json = "{\"components\": {\"version\": \"0.5.21\", \"baseUrl\": \""
                + mirror.toURI().toURL() + "\", \"items\": ["
                + "{\"name\": \"sysroot-x86_64-w64-mingw32\", \"kind\": \"sysroot\", "
                + "\"target\": \"x86_64-w64-mingw32\", \"file\": \"" + sysFile.getName()
                + "\", \"sha256\": \"" + sha256Hex(sysroot) + "\", \"size\": 1}"
                + "]}}";
        TinycComponents.Manifest mf = TinycComponents.parseManifest(json);
        File[] dirs = TinycComponents.mapTarget(
                mf, new File(base, "cache"), "x86_64-w64-mingw32",
                new File(base, "work"));
        check("components map win32: libtcc1.a lands in toolchain lib",
                new File(dirs[0], "lib/libtcc1.a").isFile());
        check("components map win32: win32 tree copied beside it",
                new File(dirs[0], "win32/lib/libtcc1.a").isFile()
                        && new File(dirs[0], "win32/lib/kernel32.def").isFile());
        check("components map win32: headers in toolchain and sysroot include",
                new File(dirs[0], "include/win.h").isFile()
                        && new File(dirs[1], "include/win.h").isFile()
                        && new File(dirs[1], "include/libtcc.h").isFile());
        check("components map win32: sysroot lib carries the win32 lib tree",
                new File(dirs[1], "lib/libtcc1.a").isFile()
                        && new File(dirs[1], "lib/kernel32.def").isFile());
    }

    /* 轮 213：服务镜像提供者。镜像是独立组件 svcimg-<arch>-none，
     * 只在 provideServiceImage 被以该架构文件名调用时才下载。
     * 轮 236：组件内容是部署单元一对（peer 镜像 + 分区计划），
     * 两个名字都可按名取。 */
    private static void testSvcImgProvider() throws Exception {
        File base = Files.createTempDirectory("tinyc-svcimg").toFile();
        File mirror = new File(base, "mirror");
        mirror.mkdirs();
        Map<String, byte[]> imgEntries = new LinkedHashMap<>();
        imgEntries.put("sysroot/x86_64-none/lib/tcc/service-x86_64-peer-none.img",
                "fake-service-image".getBytes());
        imgEntries.put("sysroot/x86_64-none/lib/tcc/peerplan-x86_64.bin",
                "fake-peer-plan".getBytes());
        byte[] img = tarGz(imgEntries);
        File imgFile = new File(mirror,
                "tinyc-svcimg-x86_64-none-0.5.21.tar.gz");
        Files.write(imgFile.toPath(), img);
        String json = "{\"components\": {\"version\": \"0.5.21\", \"baseUrl\": \""
                + mirror.toURI().toURL() + "\", \"items\": ["
                + "{\"name\": \"svcimg-x86_64-none\", \"kind\": \"svcimg\", "
                + "\"target\": \"x86_64-none\", \"file\": \"" + imgFile.getName()
                + "\", \"sha256\": \"" + sha256Hex(img) + "\", \"size\": 1}"
                + "]}}";
        TinycComponents.Manifest mf = TinycComponents.parseManifest(json);
        TinycComponents.Item it = mf.item("svcimg-x86_64-none");
        check("svcimg manifest: item parsed with kind svcimg",
                it != null && "svcimg".equals(it.kind)
                        && "x86_64-none".equals(it.target));
        File cacheBase = new File(base, "cache");
        TinycComponents.initComponentRuntime(mf, cacheBase);

        // 不成部署名的名字不提供、也不留获取错误。
        TinycComponents.clearSvcFetchError();
        check("svcimg provider: non-pair name not provided",
                TinycComponents.provideServiceImage(
                        "service-x86_64-linux-gnu.img") == null
                        && TinycComponents.takeSvcFetchError() == null);

        // 首次按名取：下载恰该归档，返回缓存内路径、字节对。
        String path = TinycComponents.provideServiceImage(
                "service-x86_64-peer-none.img");
        File root = TinycComponents.cacheRoot(mf, cacheBase);
        check("svcimg provider: image fetched into the cache layout",
                path != null && path.equals(new File(root,
                        "sysroot/x86_64-none/lib/tcc/service-x86_64-peer-none.img")
                        .getAbsolutePath())
                        && "fake-service-image".equals(
                                Files.readString(new File(path).toPath())));
        check("svcimg provider: exactly the svcimg archive was downloaded",
                new File(new File(root, "downloads"),
                        "tinyc-svcimg-x86_64-none-0.5.21.tar.gz").isFile());

        // 对中另一名也按名取到（同一组件、同一缓存）。
        String planPath = TinycComponents.provideServiceImage(
                "peerplan-x86_64.bin");
        check("svcimg provider: plan fetched by its own name",
                planPath != null && planPath.equals(new File(root,
                        "sysroot/x86_64-none/lib/tcc/peerplan-x86_64.bin")
                        .getAbsolutePath())
                        && "fake-peer-plan".equals(
                                Files.readString(new File(planPath).toPath())));

        // 镜像源撤掉后二次取走标记，不再下载。
        for (File f : mirror.listFiles()) {
            f.delete();
        }
        check("svcimg provider: second call served from the cache marker",
                path.equals(TinycComponents.provideServiceImage(
                        "service-x86_64-peer-none.img")));

        // 清单里没有的架构：返回 null，获取错误点名该组件留给浮现层，
        // 取出一次后即清空。
        TinycComponents.clearSvcFetchError();
        String notProvided = TinycComponents.provideServiceImage(
                "service-aarch64-peer-none.img");
        String stashed = TinycComponents.takeSvcFetchError();
        check("svcimg provider: unknown arch returns null, error stashed by name",
                notProvided == null && stashed != null
                        && stashed.contains("svcimg-aarch64-none")
                        && TinycComponents.takeSvcFetchError() == null);
    }
}
