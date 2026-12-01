package tinyc;

import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.io.ByteArrayOutputStream;
import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.concurrent.atomic.AtomicReference;

import static java.lang.foreign.ValueLayout.JAVA_INT;

/**
 * 绑定层测试：四组用例，任一断言失败抛 AssertionError 并以非零码退出。
 * 运行方式见 run-tests.sh。
 */
public final class TinyCTest {

    private static int passed = 0;

    private static void check(boolean cond, String name) {
        if (!cond) {
            throw new AssertionError("FAILED: " + name);
        }
        passed++;
        System.out.println("PASS: " + name);
    }

    public static void main(String[] args) throws Throwable {
        System.out.println("native file: " + TinyC.nativeFile());
        System.out.println("runtime dir: " + TinyC.runtimeDir());
        System.out.println("hasCli: " + TinyC.hasCli());

        testApiCompileAndCall();
        testRunCli();
        testDynamicInclude();
        testIoCaptureAndUpcall();
        testCliWithIo();
        testCliRunStdioThroughIo();
        testAddSymbol();
        testRunModes();
        testImageLoader();
        testDarwinDylibExtraction();

        System.out.println("ALL TESTS PASSED (" + passed + " checks)");
    }

    /** 用例 1：API 编译源码字符串、relocate、取符号调用并断言返回值。 */
    private static void testApiCompileAndCall() throws Throwable {
        try (TccSession s = TinyC.newSession()) {
            check(s.setOutputType(TinyC.TCC_OUTPUT_MEMORY) == 0, "api: setOutputType(MEMORY)");
            int rc = s.compileString("int add(int a, int b) { return a + b; }\n");
            check(rc == 0, "api: compileString rc==0 (got " + rc + ")");
            check(s.relocate() == 0, "api: relocate rc==0");
            MemorySegment fn = s.getSymbol("add");
            check(fn != null, "api: getSymbol(add) found");
            MethodHandle mh = TinyC.functionHandle(fn,
                    FunctionDescriptor.of(JAVA_INT, JAVA_INT, JAVA_INT));
            int v = (int) mh.invokeExact(40, 2);
            check(v == 42, "api: add(40, 2) == 42 (got " + v + ")");
        }
    }

    /** 用例 2：runCli 编译一个 .c 到可执行文件，运行并断言退出码与输出。 */
    private static void testRunCli() throws Exception {
        check(TinyC.hasCli(), "cli: native file exports a main entry");
        Path dir = Files.createTempDirectory("tinyc-cli");
        Path src = dir.resolve("hello.c");
        Files.writeString(src, "#include <stdio.h>\n"
                + "int main(void) { printf(\"hello-from-tcc\\n\"); return 7; }\n");
        Path exe = dir.resolve("hello");
        int rc = TinyC.runCli("-o", exe.toString(), src.toString());
        check(rc == 0, "cli: runCli rc==0 (got " + rc + ")");
        check(Files.isExecutable(exe), "cli: output file is executable");

        Process p = new ProcessBuilder(exe.toString()).redirectErrorStream(true).start();
        String out = new String(p.getInputStream().readAllBytes(), StandardCharsets.UTF_8);
        int exit = p.waitFor();
        check(exit == 7, "cli: compiled program exit code == 7 (got " + exit + ")");
        check(out.contains("hello-from-tcc"), "cli: compiled program output contains hello-from-tcc");
    }

    /** 用例 3：动态添加——指定本地目录的头文件并成功 include，全程不拷贝。 */
    private static void testDynamicInclude() throws Throwable {
        Path dir = Files.createTempDirectory("tinyc-inc");
        Files.writeString(dir.resolve("mylib.h"),
                "#pragma once\n#define MAGIC_NUMBER 42\n"
                        + "static int magic(void) { return MAGIC_NUMBER; }\n");
        try (TccSession s = TinyC.newSession()) {
            check(s.addIncludePath(dir.toString()) == 0, "dyn: addIncludePath rc==0");
            check(s.setOutputType(TinyC.TCC_OUTPUT_MEMORY) == 0, "dyn: setOutputType(MEMORY)");
            int rc = s.compileString("#include \"mylib.h\"\nint get_magic(void) { return magic(); }\n");
            check(rc == 0, "dyn: compileString with local header rc==0 (got " + rc + ")");
            check(s.relocate() == 0, "dyn: relocate rc==0");
            MemorySegment fn = s.getSymbol("get_magic");
            check(fn != null, "dyn: getSymbol(get_magic) found");
            MethodHandle mh = TinyC.functionHandle(fn, FunctionDescriptor.of(JAVA_INT));
            int v = (int) mh.invokeExact();
            check(v == 42, "dyn: get_magic() == 42 (got " + v + ")");
        }
    }

    /** 用例 4：IO——错误通道经 upcall 进 Capturing；写/读跳板各做一次往返调用。 */
    private static void testIoCaptureAndUpcall() throws Throwable {
        TccIO.Capturing cap = TccIO.capturing();
        try (TccSession s = TinyC.newSession()) {
            s.setIO(cap);
            s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
            int rc = s.compileString("int broken( { return 1; }\n");
            check(rc == -1, "io: broken source rc==-1 (got " + rc + ")");
            check(cap.errText().contains("error"),
                    "io: captured stderr contains 'error' (got: " + cap.errText().trim() + ")");
        }

        // 写跳板往返：把 upcall stub 当作 C 函数指针经 downcall 调一次
        TccIO.Capturing cap2 = TccIO.capturing();
        AtomicReference<Throwable> sink = new AtomicReference<>();
        try (Arena arena = Arena.ofConfined()) {
            MemorySegment stub = TccIoUpcalls.writeStub(false, cap2, arena, sink);
            MethodHandle call = TinyC.functionHandle(stub, TccIoUpcalls.WRITE_DESCRIPTOR);
            byte[] payload = "abc".getBytes(StandardCharsets.UTF_8);
            MemorySegment buf = arena.allocateFrom(ValueLayout.JAVA_BYTE, payload);
            int n = (int) call.invokeExact(MemorySegment.NULL, buf, (long) payload.length);
            check(n == 3, "io: write upcall returned 3 (got " + n + ")");
            check(cap2.outText().equals("abc"), "io: write upcall delivered bytes 'abc'");
            check(sink.get() == null, "io: no callback error stored");
        }

        // 读跳板往返：把 upcall stub 当作 C 函数指针经 downcall 调，
        // readIn 备好的字节写进 C 缓冲区，耗尽后返回 0 (EOF)
        byte[] feed = "hello".getBytes(StandardCharsets.UTF_8);
        TccIO feeder = new TccIO() {
            private int pos;

            @Override
            public int writeOut(byte[] data) {
                return data.length;
            }

            @Override
            public int writeErr(byte[] data) {
                return data.length;
            }

            @Override
            public int readIn(byte[] buf) {
                if (pos >= feed.length) {
                    return 0;
                }
                int n = Math.min(buf.length, feed.length - pos);
                System.arraycopy(feed, pos, buf, 0, n);
                pos += n;
                return n;
            }
        };
        AtomicReference<Throwable> sink2 = new AtomicReference<>();
        try (Arena arena = Arena.ofConfined()) {
            MemorySegment stub = TccIoUpcalls.readStub(feeder, arena, sink2);
            MethodHandle call = TinyC.functionHandle(stub, TccIoUpcalls.READ_DESCRIPTOR);
            MemorySegment buf = arena.allocate(16);
            int n = (int) call.invokeExact(MemorySegment.NULL, buf, 16L);
            check(n == 5, "io: read upcall returned 5 (got " + n + ")");
            check(buf.getString(0, StandardCharsets.UTF_8).equals("hello"),
                    "io: read upcall delivered bytes 'hello'");
            int n2 = (int) call.invokeExact(MemorySegment.NULL, buf, 16L);
            check(n2 == 0, "io: read upcall EOF returns 0 (got " + n2 + ")");
            check(sink2.get() == null, "io: no read callback error stored");
        }

        // 读跳板异常：readIn 抛异常时 stub 向 C 返回 -1、异常存进 sink，不穿 C 边界
        TccIO throwingRead = new TccIO() {
            @Override
            public int writeOut(byte[] data) {
                return data.length;
            }

            @Override
            public int writeErr(byte[] data) {
                return data.length;
            }

            @Override
            public int readIn(byte[] buf) {
                throw new IllegalStateException("boom-read");
            }
        };
        AtomicReference<Throwable> sink3 = new AtomicReference<>();
        try (Arena arena = Arena.ofConfined()) {
            MemorySegment stub = TccIoUpcalls.readStub(throwingRead, arena, sink3);
            MethodHandle call = TinyC.functionHandle(stub, TccIoUpcalls.READ_DESCRIPTOR);
            MemorySegment buf = arena.allocate(8);
            int n = (int) call.invokeExact(MemorySegment.NULL, buf, 8L);
            check(n == -1, "io: read upcall exception returns -1 (got " + n + ")");
            check(sink3.get() instanceof IllegalStateException,
                    "io: read exception stored in sink");
        }
    }

    private static final AtomicInteger HOST_CALLS = new AtomicInteger();

    private static int hostMul(int a, int b) {
        HOST_CALLS.incrementAndGet();
        return a * b;
    }

    /**
     * 用例 7：addSymbol——Java 方法经 Panama upcall stub 做成函数指针
     * 注册为宿主函数，编译产物在源码里按名字直接调用：取符号调用与
     * run 两条路线都断言结果与 Java 侧副作用（调用计数）。注册过宿主
     * 符号的会话再 outputFile 必须被守卫拒绝。注意顺序：先设输出
     * 类型再 addSymbol——符号表由设输出类型时建立。
     */
    private static void testAddSymbol() throws Throwable {
        MethodHandle mh = MethodHandles.lookup().findStatic(TinyCTest.class, "hostMul",
                MethodType.methodType(int.class, int.class, int.class));
        FunctionDescriptor desc = FunctionDescriptor.of(JAVA_INT, JAVA_INT, JAVA_INT);
        HOST_CALLS.set(0);

        // 取符号调用路线
        try (Arena arena = Arena.ofConfined()) {
            MemorySegment stub = Linker.nativeLinker().upcallStub(mh, desc, arena);
            try (TccSession s = TinyC.newSession()) {
                check(s.setOutputType(TinyC.TCC_OUTPUT_MEMORY) == 0, "symbol: setOutputType(MEMORY)");
                check(s.addSymbol("host_mul", stub) == 0, "symbol: addSymbol rc==0");
                int rc = s.compileString("extern int host_mul(int, int);\n"
                        + "int use_host(void) { return host_mul(6, 7); }\n");
                check(rc == 0, "symbol: compileString rc==0 (got " + rc + ")");
                check(s.relocate() == 0, "symbol: relocate rc==0");
                MemorySegment fn = s.getSymbol("use_host");
                check(fn != null, "symbol: getSymbol(use_host) found");
                MethodHandle call = TinyC.functionHandle(fn, FunctionDescriptor.of(JAVA_INT));
                int v = (int) call.invokeExact();
                check(v == 42, "symbol: use_host() == 42 (got " + v + ")");
                check(HOST_CALLS.get() == 1,
                        "symbol: host method called once (got " + HOST_CALLS.get() + ")");
                boolean refused = false;
                try {
                    s.outputFile("/tmp/tinyc-addsymbol-never.o");
                } catch (TccException e) {
                    refused = e.getMessage() != null && e.getMessage().contains("addSymbol");
                }
                check(refused, "symbol: outputFile refused after addSymbol");
            }
        }

        // run 路线
        try (Arena arena = Arena.ofConfined()) {
            MemorySegment stub = Linker.nativeLinker().upcallStub(mh, desc, arena);
            try (TccSession s = TinyC.newSession()) {
                check(s.setOutputType(TinyC.TCC_OUTPUT_MEMORY) == 0,
                        "symbol-run: setOutputType(MEMORY)");
                check(s.addSymbol("host_mul", stub) == 0, "symbol-run: addSymbol rc==0");
                int rc = s.compileString("extern int host_mul(int, int);\n"
                        + "int main(void) { return host_mul(6, 7) == 42 ? 0 : 1; }\n");
                check(rc == 0, "symbol-run: compileString rc==0 (got " + rc + ")");
                check(s.run("prog") == 0, "symbol-run: run rc==0");
                check(HOST_CALLS.get() == 2,
                        "symbol-run: host method called again (got " + HOST_CALLS.get() + ")");
            }
        }
    }

    /**
     * 用例 5：runCli 带 IO——三通道经 tcc_io_callback 组成 TCCIO 传给
     * tinyc_main_io：编译器自身输出（--version、-E）经 writeOut 捕获、
     * 诊断经 writeErr 捕获、writeOut 抛异常时原生调用返回后以
     * TccException 重抛。readIn 随 TCCIO 一并传给内核，其跳板往返
     * 见用例 4；-run 目标程序经同一 IO 读 stdin、写 stdout/stderr，
     * 见用例 6。
     */
    private static void testCliWithIo() throws Exception {
        TccIO.Capturing cap = TccIO.capturing();
        int rc = TinyC.runCli(cap, "--version");
        check(rc == 0, "cli-io: --version rc==0 (got " + rc + ")");
        check(cap.outText().contains("version"),
                "cli-io: --version output captured by writeOut (got: " + cap.outText().trim() + ")");

        Path dir = Files.createTempDirectory("tinyc-cli-io");
        Path src = dir.resolve("pp.c");
        Files.writeString(src, "#define MARKER 1234\nint marker_value = MARKER;\n");
        TccIO.Capturing capPp = TccIO.capturing();
        rc = TinyC.runCli(capPp, "-E", src.toString());
        check(rc == 0, "cli-io: -E rc==0 (got " + rc + ")");
        check(capPp.outText().contains("marker_value = 1234"),
                "cli-io: preprocessed output captured by writeOut");

        Path bad = dir.resolve("bad.c");
        Files.writeString(bad, "int broken( { return 1; }\n");
        TccIO.Capturing capErr = TccIO.capturing();
        rc = TinyC.runCli(capErr, "-c", bad.toString(), "-o", dir.resolve("bad.o").toString());
        check(rc != 0, "cli-io: broken source rc!=0 (got " + rc + ")");
        check(capErr.errText().contains("error"),
                "cli-io: diagnostics captured by writeErr (got: " + capErr.errText().trim() + ")");

        TccIO throwingOut = new TccIO() {
            @Override
            public int writeOut(byte[] data) {
                throw new IllegalStateException("boom-out");
            }

            @Override
            public int writeErr(byte[] data) {
                return data.length;
            }

            @Override
            public int readIn(byte[] buf) {
                return 0;
            }
        };
        boolean rethrown = false;
        try {
            TinyC.runCli(throwingOut, "--version");
        } catch (TccException e) {
            rethrown = e.getCause() instanceof IllegalStateException;
        }
        check(rethrown, "cli-io: writeOut exception rethrown as TccException after the native call");
    }

    /**
     * 用例 6：runCli 带 IO 跑 -run——目标程序的 stdin 由 readIn 喂入、
     * stdout 回到 writeOut、stderr 回到 writeErr：程序把 stdin 原样
     * 回显到 stdout，另向 stderr 写一行标记，退出码原样返回。
     */
    private static void testCliRunStdioThroughIo() throws Exception {
        byte[] feed = "java-stdin-echo\n".getBytes(StandardCharsets.UTF_8);
        ByteArrayOutputStream outBuf = new ByteArrayOutputStream();
        ByteArrayOutputStream errBuf = new ByteArrayOutputStream();
        TccIO io = new TccIO() {
            private int pos;

            @Override
            public int writeOut(byte[] data) {
                outBuf.write(data, 0, data.length);
                return data.length;
            }

            @Override
            public int writeErr(byte[] data) {
                errBuf.write(data, 0, data.length);
                return data.length;
            }

            @Override
            public int readIn(byte[] buf) {
                if (pos >= feed.length) {
                    return 0;
                }
                int n = Math.min(buf.length, feed.length - pos);
                System.arraycopy(feed, pos, buf, 0, n);
                pos += n;
                return n;
            }
        };

        Path dir = Files.createTempDirectory("tinyc-cli-run-io");
        Path src = dir.resolve("echo.c");
        Files.writeString(src, "#include <stdio.h>\n"
                + "int main(void) { int c;\n"
                + "  while ((c = getchar()) != EOF) putchar(c);\n"
                + "  fprintf(stderr, \"run-err\\n\");\n"
                + "  return 5; }\n");
        int rc = TinyC.runCli(io, "-run", src.toString());
        check(rc == 5, "cli-run-io: -run rc==5 (got " + rc + ")");
        check(new String(outBuf.toByteArray(), StandardCharsets.UTF_8).equals("java-stdin-echo\n"),
                "cli-run-io: stdin echoed to writeOut (got: "
                        + new String(outBuf.toByteArray(), StandardCharsets.UTF_8).trim() + ")");
        check(new String(errBuf.toByteArray(), StandardCharsets.UTF_8).equals("run-err\n"),
                "cli-run-io: program stderr delivered to writeErr (got: "
                        + new String(errBuf.toByteArray(), StandardCharsets.UTF_8).trim() + ")");
    }

    /** 用例：带模式参数的 run（tcc_run_mode）——进程内与子进程两模式
     * 的退出码，子进程模式下崩溃报信号而宿主存活。 */
    private static void testRunModes() throws Throwable {
        boolean windows = System.getProperty("os.name", "").contains("Windows");
        try (TccSession s = TinyC.newSession()) {
            s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
            check(s.compileString("int main(void) { return 7; }\n") == 0,
                    "run-mode: compile in-process guest");
            RunStatus st = s.runMode("in-process", "prog");
            check(st.kind.equals("exited") && st.exitCode == 7,
                    "run-mode: in-process exit code 7 (got " + st + ")");
        }
        try (TccSession s = TinyC.newSession()) {
            s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
            check(s.compileString("int main(void) { return 42; }\n") == 0,
                    "run-mode: compile subprocess guest");
            RunStatus st = s.runMode("subprocess", "prog");
            check(st.kind.equals("exited") && st.exitCode == 42,
                    "run-mode: subprocess exit code 42 (got " + st + ")");
        }
        // 注册宿主符号 + 子进程模式：注册的是 C 库的 abs（地址在已
        // 加载模块内，可经模块相对偏移在子进程里重建）。Windows
        // 上走镜像转移——子进程是本 JVM 带自己原来的命令行重新
        // 拉起、加载本库时在 tinyc_init 末尾接管；POSIX 上子进程
        // 是 fork、继承符号。两边 guest 的退出码都必须来自宿主
        // 函数，而不是子进程死在命令行解析上的假象。
        try (TccSession s = TinyC.newSession()) {
            s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
            MemorySegment hostAbs = Linker.nativeLinker().defaultLookup()
                    .find("abs").orElseThrow();
            check(s.addSymbol("host_abs", hostAbs) == 0,
                    "run-mode: addSymbol host_abs rc==0");
            check(s.compileString("extern int host_abs(int);\n"
                    + "int main(void) { return host_abs(-42); }\n") == 0,
                    "run-mode: compile subprocess host-symbol guest");
            RunStatus st = s.runMode("subprocess", "prog");
            check(st.kind.equals("exited") && st.exitCode == 42,
                    "run-mode: subprocess with host symbol exit code 42 (got " + st + ")");
        }
        if (!windows) {
            try (TccSession s = TinyC.newSession()) {
                s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
                check(s.compileString(
                        "int main(void) { *(volatile int*)0 = 1; return 0; }\n") == 0,
                        "run-mode: compile crashing guest");
                RunStatus st = s.runMode("subprocess", "prog");
                check(st.kind.equals("signaled") && st.signal == 11,
                        "run-mode: subprocess crash is signal 11 (got " + st + ")");
            }
        }
        try (TccSession s = TinyC.newSession()) {
            s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
            s.compileString("int main(void) { return 0; }\n");
            boolean threw = false;
            try {
                s.runMode("sideways", "prog");
            } catch (TccException e) {
                threw = e.getMessage().contains("unknown run mode");
            }
            check(threw, "run-mode: unknown mode rejected by name");
        }
    }

    /** 用例：用户态装载器（tinyc_image_*）——用本包 CLI 编出映像，
     * 装入后两模式运行，并验内存装入与非映像拒绝。 */
    private static void testImageLoader() throws Exception {
        boolean windows = System.getProperty("os.name", "").contains("Windows");
        boolean mac = System.getProperty("os.name", "").contains("Mac");
        Path dir = Files.createTempDirectory("tinyc-image-test");
        Path src = dir.resolve("guest.c");
        Path img = dir.resolve("guest");
        Files.writeString(src, "int main(void) { return 42; }\n");
        String[] cliArgs = windows
                ? new String[]{src.toString(), "-o", img.toString()}
                : new String[]{"-shared", src.toString(), "-o", img.toString()};
        int rc = TinyC.runCli(null, cliArgs);
        check(rc == 0, "image: CLI builds the guest image (rc=" + rc + ")");
        // Each native sub-step prints before it runs: a host process
        // killed inside native code dies without a stack or a check
        // line, so the last progress line is the only record of
        // which sub-step killed it (CI run 46494039752, windows
        // step 23: the npm consumer died with exit 127 and no
        // output past the previous check).
        // On macOS the guest above is a Mach-O dylib (-shared on a
        // Mach-O host) and the loader only accepts ELF images on ELF
        // hosts and PE images on Windows, so on macOS the load is
        // expected to fail with that rejection, not to run.
        if (mac) {
            System.out.println("  image: load (file, rejected on macOS)");
            boolean threw = false;
            try {
                TccImage.load(img);
            } catch (TccException e) {
                threw = e.getMessage() != null
                        && e.getMessage().contains("Mach-O images are not supported");
            }
            check(threw, "image: a Mach-O guest is rejected on macOS");
            byte[] bytes = Files.readAllBytes(img);
            System.out.println("  image: load from memory (rejected on macOS)");
            threw = false;
            try {
                TccImage.loadMemory(bytes, "guest");
            } catch (TccException e) {
                threw = e.getMessage() != null
                        && e.getMessage().contains("Mach-O images are not supported");
            }
            check(threw, "image: a Mach-O guest from memory is rejected on macOS");
        } else {
        System.out.println("  image: load (file)");
        try (TccImage image = TccImage.load(img)) {
            if (!windows) {
                check(image.symbol("main") != null, "image: symbol(main) found");
            }
            System.out.println("  image: run in-process");
            RunStatus st = image.run("in-process", "guest");
            check(st.kind.equals("exited") && st.exitCode == 42,
                    "image: in-process run exit code 42 (got " + st + ")");
            System.out.println("  image: run subprocess");
            RunStatus st2 = image.run("subprocess", "guest");
            check(st2.kind.equals("exited") && st2.exitCode == 42,
                    "image: subprocess run exit code 42 (got " + st2 + ")");
        }
        byte[] bytes = Files.readAllBytes(img);
        System.out.println("  image: load from memory + run in-process");
        try (TccImage image = TccImage.loadMemory(bytes, "guest")) {
            RunStatus st = image.run("in-process", "guest");
            check(st.kind.equals("exited") && st.exitCode == 42,
                    "image: memory run exit code 42 (got " + st + ")");
        }
        }
        boolean threw = false;
        try {
            TccImage.load(src);
        } catch (TccException e) {
            threw = true;
        }
        check(threw, "image: a C source file is rejected as an image");
    }

    /** 用例：macOS 双形态提取 —— 对合成的 Mach-O 双形态文件解析
     * (__TINYC,__dylib) 节并原样抽出，不依赖工具链。 */
    private static void testDarwinDylibExtraction() throws Throwable {
        byte[] payload = fakeDylibPayload(512);
        byte[] dual = buildSyntheticDual(payload);
        long[] sect = Native.findEmbeddedDylibSection(dual);
        check(sect != null && sect[0] == 4096 && sect[1] == payload.length,
                "darwin-dylib: section found at offset 4096 size " + payload.length);
        check(Native.isMachODylib(payload, 0, payload.length),
                "darwin-dylib: payload is a dylib");
        check(!Native.isMachODylib(dual, 0, dual.length),
                "darwin-dylib: dual is not a dylib");
        Path tmp = Files.createTempDirectory("tinyc-r37-");
        Path dualPath = tmp.resolve("dual");
        Path cache = tmp.resolve("cache");
        Path out = null;
        try {
            Files.write(dualPath, dual);
            out = Native.extractEmbeddedDylib(dualPath, cache);
            check(out != null, "darwin-dylib: extraction returns a path");
            check(Arrays.equals(Files.readAllBytes(out), payload),
                    "darwin-dylib: extracted bytes equal the embedded dylib");
            check(Native.extractEmbeddedDylib(dualPath, cache).equals(out),
                    "darwin-dylib: second extraction reuses the cache");
            Native.ExtractResult first = Native.extractEmbeddedDylibDetailed(dualPath, cache);
            check(first.extracted && "cached".equals(first.reason) && first.path.equals(out),
                    "darwin-dylib: detailed outcome is cached on the second call");
            check(Native.extractEmbeddedDylibDetailed(tmp.resolve("missing"), cache).reason.equals("read-failed"),
                    "darwin-dylib: detailed reason is read-failed for a missing file");
            Path elfPath = tmp.resolve("elf");
            byte[] elf = new byte[64];
            elf[0] = 0x7f; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
            Files.write(elfPath, elf);
            check(Native.extractEmbeddedDylibDetailed(elfPath, cache).reason.equals("not-a-macho"),
                    "darwin-dylib: detailed reason is not-a-macho for an ELF file");
            Path badPath = tmp.resolve("bad");
            Files.write(badPath, buildSyntheticDual(new byte[64]));
            check(Native.extractEmbeddedDylibDetailed(badPath, cache).reason.equals("bad-dylib-magic"),
                    "darwin-dylib: detailed reason is bad-dylib-magic for non-dylib bytes");
            check(Native.findEmbeddedDylibSection(new byte[0]) == null,
                    "darwin-dylib: empty file has no section");
            check(Native.findEmbeddedDylibSection(new byte[16]) == null,
                    "darwin-dylib: short file has no section");
            check(Native.extractEmbeddedDylib(tmp.resolve("missing"), cache) == null,
                    "darwin-dylib: missing file returns null");
        } finally {
            if (out != null) {
                Files.deleteIfExists(out);
            }
            Files.deleteIfExists(dualPath);
            Files.deleteIfExists(tmp.resolve("elf"));
            Files.deleteIfExists(tmp.resolve("bad"));
            Files.deleteIfExists(cache);
            Files.deleteIfExists(tmp);
        }
    }

    private static byte[] fakeDylibPayload(int size) {
        byte[] payload = new byte[size];
        Arrays.fill(payload, (byte) 0xab);
        ByteBuffer.wrap(payload).order(ByteOrder.LITTLE_ENDIAN)
                .putInt(0, (int) 0xfeedfacfL).putInt(4, 0x01000007)
                .putInt(8, 3).putInt(12, 6); // MH_DYLIB
        return payload;
    }

    /* Minimal Mach-O 64-bit executable: a __TEXT segment with one
     * __text section, then a __TINYC segment with one __dylib
     * section whose bytes are the payload. */
    private static byte[] buildSyntheticDual(byte[] payload) {
        int headerSize = 32;
        int segSize = 72 + 80; // LC_SEGMENT_64 + one section_64
        int payloadOffset = 4096;
        byte[] buf = new byte[payloadOffset + payload.length];
        ByteBuffer bb = ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN);
        bb.putInt(0, (int) 0xfeedfacfL);
        bb.putInt(4, 0x01000007);
        bb.putInt(8, 3);
        bb.putInt(12, 2); // MH_EXECUTE
        bb.putInt(16, 2); // ncmds
        bb.putInt(20, segSize * 2); // sizeofcmds
        // __TEXT segment (must be skipped).
        int off = headerSize;
        bb.putInt(off, 0x19);
        bb.putInt(off + 4, segSize);
        putName(bb, off + 8, "__TEXT");
        bb.putInt(off + 64, 1);
        int sec = off + 72;
        putName(bb, sec, "__text");
        putName(bb, sec + 16, "__TEXT");
        bb.putLong(sec + 32, 0x100000000L);
        bb.putLong(sec + 40, 0x10L);
        bb.putInt(sec + 48, payloadOffset);
        // __TINYC segment with the __dylib section.
        off += segSize;
        bb.putInt(off, 0x19);
        bb.putInt(off + 4, segSize);
        putName(bb, off + 8, "__TINYC");
        bb.putInt(off + 64, 1);
        sec = off + 72;
        putName(bb, sec, "__dylib");
        putName(bb, sec + 16, "__TINYC");
        bb.putLong(sec + 32, 0x100000000L + payloadOffset);
        bb.putLong(sec + 40, payload.length);
        bb.putInt(sec + 48, payloadOffset);
        System.arraycopy(payload, 0, buf, payloadOffset, payload.length);
        return buf;
    }

    private static void putName(ByteBuffer bb, int off, String name) {
        byte[] bytes = name.getBytes(StandardCharsets.US_ASCII);
        for (int i = 0; i < bytes.length; i++) {
            bb.put(off + i, bytes[i]);
        }
    }
}
