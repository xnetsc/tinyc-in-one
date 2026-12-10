package com.tinyc;

import java.io.File;

/**
 * TinyC 会话式 API，语义与 libtcc 的 {@code tcc_*} 一一对应（规格第 4 节）。
 *
 * <p>典型用法：</p>
 * <pre>{@code
 * try (Tinyc t = Tinyc.create()) {
 *     t.setOutputType(Tinyc.OUTPUT_OBJ);
 *     t.addIncludePath("/data/data/com.example/files/mylib/include");
 *     t.compileString("int answer(void) { return 42; }");
 *     t.outputFile(new File(dir, "answer.o").getAbsolutePath());
 * }
 * }</pre>
 *
 * <p>命令行语义的一次性用法走静态方法 {@link #runCli(String...)}，对应
 * 双形态文件的 {@code tinyc_main} 入口：参数解析、报错、输出与命令行逐字
 * 一致，返回退出码。runCli 内部串行（规格 4.3 第 3 条），不可多线程同时调用；
 * 会话式 API 的单个实例同样不是线程安全的，不要跨线程共用一个实例。</p>
 *
 * <p>注意 {@code -run} 语义：{@link #run(String, String...)} 是把编译出的
 * 代码在本进程内直接运行，目标程序的 exit 与崩溃都落到宿主进程头上。</p>
 */
public final class Tinyc implements AutoCloseable {

    // 与 libtcc.h 的 TCC_OUTPUT_* 一致
    public static final int OUTPUT_MEMORY = 1;
    public static final int OUTPUT_EXE = 2;
    public static final int OUTPUT_OBJ = 3;
    public static final int OUTPUT_DLL = 4;
    public static final int OUTPUT_PREPROCESS = 5;

    /** 编译错误 / 警告回调，对应 tcc_set_error_func。msg 已包含 "file:line: error: ..." 格式。 */
    public interface ErrorListener {
        void onError(String msg);
    }

    /**
     * 宿主函数，经 {@link #addSymbol} 注入后可被编译产物按名字直接调用。
     * args 按注册签名的参数顺序装箱（Integer / Long / Double），返回装箱
     * 后的值；签名返回为 v（void）时返回值被忽略，返回 null 即可。
     * 签名为数值类型而返回 null 时原生侧按 0 处理。
     */
    public interface HostFunction {
        Object invoke(Object... args);
    }

    /** addSymbol 的跳板槽位上限：全进程所有会话合计（JNI 层固定表）。 */
    public static final int MAX_HOST_SYMBOLS = 16;

    private static final Object CLI_LOCK = new Object();
    private static volatile String kernelPath; // 双形态文件真实路径，runCli 用作 argv[0]

    private long state;
    private TinycIO io;              // 强引用钉住回调，直到 close（规格 6.5 第 3 条）
    private ErrorListener errorListener; // 同上
    private final java.util.List<HostFunction> hostFunctions =
            new java.util.ArrayList<>(); // 同上：钉住注入的宿主函数
    private boolean hostSymbolRegistered; // 注册过宿主符号则 outputFile 拒绝
    private TinycAssets.Paths bundledPaths;
    private boolean sysrootApplied;

    private Tinyc(long state) {
        this.state = state;
    }

    /** 创建一个编译会话，对应 tcc_new。 */
    public static Tinyc create() {
        TinycNative.ensureLoaded();
        long s = TinycNative.nativeNew();
        if (s == 0) {
            throw new TinycException("tcc_new returned null");
        }
        return new Tinyc(s);
    }

    /**
     * 创建会话并绑定 AAR 内置的 toolchain / sysroot（见 TinycAssets）。
     * 先加载该目标的 .so（一个进程只能加载一个目标，见
     * {@link TinycNative#ensureLoaded(String)}），再建会话。
     * sysroot 的系统头与库路径在第一次编译动作前才注册到原生层，
     * 保证此前 addIncludePath 等用户路径排在 sysroot 之前（规格 5.2）。
     */
    public static Tinyc create(TinycAssets.Paths paths) {
        if (paths != null) {
            TinycNative.ensureLoaded(paths.triple);
        }
        Tinyc t = create();
        t.useBundledPaths(paths);
        return t;
    }

    /** 记录内置路径：lib 路径（toolchain 目录）立即设置，其余延迟到首次编译前注册。 */
    public void useBundledPaths(TinycAssets.Paths paths) {
        this.bundledPaths = paths;
        if (paths != null) {
            TinycNative.nativeSetLibPath(state, paths.toolchainDir.getAbsolutePath());
        }
    }

    private void applySysrootIfNeeded() {
        if (bundledPaths != null && !sysrootApplied) {
            sysrootApplied = true;
            File sysinclude = new File(bundledPaths.sysrootDir, "include");
            if (sysinclude.isDirectory()) {
                TinycNative.nativeAddSysincludePath(state, sysinclude.getAbsolutePath());
            }
            // The bionic tree keeps the machine-specific headers
            // (asm/, machine/) under include/<triple>/, and the
            // top-level headers reach them as <asm/...>; without
            // this second path even #include <string.h> fails
            // (sys/types.h -> linux/types.h -> asm/types.h).
            // Only the android targets have that subdir; the other
            // targets keep their headers flat under include/.
            File tripleInclude = new File(sysinclude, bundledPaths.triple);
            if (tripleInclude.isDirectory()) {
                TinycNative.nativeAddSysincludePath(state, tripleInclude.getAbsolutePath());
            }
            // Only the targets with a sysroot lib dir (linux-gnu,
            // android, win32) register a library path: darwin links
            // the .tbd stubs from the toolchain's lib/, and wasm32
            // needs no libc at all.
            File syslib = new File(bundledPaths.sysrootDir, "lib");
            if (syslib.isDirectory()) {
                TinycNative.nativeAddLibraryPath(state, syslib.getAbsolutePath());
            }
        }
    }

    private void checkOpen() {
        if (state == 0) {
            throw new IllegalStateException("Tinyc already closed");
        }
    }

    private static void checkResult(String op, int rc) {
        if (rc == -1) {
            throw new TinycException(op + " failed");
        }
    }

    // ---- 配置 ----

    /** 对应 tcc_set_lib_path：设置 TCC 自带头与 libtcc1.a 所在目录（toolchain 目录）。 */
    public void setLibPath(String path) {
        checkOpen();
        TinycNative.nativeSetLibPath(state, path);
    }

    /** 对应 tcc_set_error_func。listener 为 null 时回到默认去向（IO 的 err 通道）。 */
    public void setErrorListener(ErrorListener listener) {
        checkOpen();
        this.errorListener = listener;
        TinycNative.nativeSetErrorListener(state, listener);
    }

    /**
     * 设置 IO 通道（规格第 6 节）。io 为 null 时恢复默认 stdio 行为。
     * 封装层持有 io 的强引用直到 close，回调不会被 GC 提前回收。
     */
    public void setIO(TinycIO io) {
        checkOpen();
        this.io = io;
        TinycNative.nativeSetIO(state, io);
    }

    /** 对应 tcc_set_options：一次传多个命令行风格选项，如 "-nostdlib -Wall"。 */
    public void setOptions(String options) {
        checkOpen();
        checkResult("tcc_set_options", TinycNative.nativeSetOptions(state, options));
    }

    /** 对应 tcc_set_output_type，必须在任何编译动作之前调用。 */
    public void setOutputType(int outputType) {
        checkOpen();
        checkResult("tcc_set_output_type", TinycNative.nativeSetOutputType(state, outputType));
    }

    // ---- 动态添加：本地真实路径（规格 5.3） ----

    /** 对应 tcc_add_include_path。用户头目录走这个接口，排在系统路径之前，可遮蔽 sysroot 同名头。 */
    public int addIncludePath(String pathname) {
        checkOpen();
        return TinycNative.nativeAddIncludePath(state, pathname);
    }

    /** 对应 tcc_add_sysinclude_path。系统头语义，排在 include 路径之后。 */
    public int addSysincludePath(String pathname) {
        checkOpen();
        return TinycNative.nativeAddSysincludePath(state, pathname);
    }

    /** 对应 tcc_add_library_path，等价命令行 -L。 */
    public int addLibraryPath(String pathname) {
        checkOpen();
        return TinycNative.nativeAddLibraryPath(state, pathname);
    }

    /** 对应 tcc_add_library，等价命令行 -l，参数是不带 lib 前缀与扩展名的库名。 */
    public int addLibrary(String libraryName) {
        checkOpen();
        return TinycNative.nativeAddLibrary(state, libraryName);
    }

    /**
     * 对应 tcc_add_file：直接给文件路径，不走 -l 搜索。
     * .c 源文件、.o、.a、.so 均可。编译源文件时也走这个接口。
     */
    public int addFile(String filename) {
        checkOpen();
        applySysrootIfNeeded();
        return TinycNative.nativeAddFile(state, filename);
    }

    /** 对应 tcc_define_symbol。value 可为 null。sym 也可写成 "NAME=value" 形式。 */
    public void defineSymbol(String sym, String value) {
        checkOpen();
        TinycNative.nativeDefineSymbol(state, sym, value);
    }

    /** 对应 tcc_undefine_symbol。 */
    public void undefineSymbol(String sym) {
        checkOpen();
        TinycNative.nativeUndefineSymbol(state, sym);
    }

    /**
     * 对应 tcc_add_symbol：把一个 Java 方法注册为宿主函数，编译产物在
     * 源码里声明 extern 后可按名字直接调用，如 signature "i(ii)" 服务
     * {@code extern int host_mul(int, int);}。
     *
     * <p>签名格式 {@code <ret>(<params>)}：ret 与 params 的类型字母为
     * i（int）、l（long）、d（double），ret 另可为 v（void）；参数至多
     * 3 个。签名不在此支持面内直接抛 IllegalArgumentException，不会
     * 静默错位。跳板槽位全进程合计 {@link #MAX_HOST_SYMBOLS} 个，
     * 用满抛 TinycException。</p>
     *
     * <p>作用域：注册的是本进程的地址，只在进程内运行成立——MEMORY
     * 输出 relocate 之后，经 {@link #run} 解析。写成文件没有意义：
     * 地址会被当绝对值写进产物，离开本进程即失效。所以本会话一旦
     * 注册过宿主符号，{@link #outputFile} 直接报错拒绝。</p>
     *
     * <p>回调在调用编译产物的线程上同步执行；fn 抛出的异常不穿 C
     * 边界，由 JNI 层存下、在当前原生调用返回后在 Java 侧原样重抛
     * （与 IO 回调同一条规矩，规格 6.5 第 1 条）。封装层持有 fn 的强
     * 引用直到 close。</p>
     */
    public void addSymbol(String name, String signature, HostFunction fn) {
        checkOpen();
        if (name == null || name.isEmpty()) {
            throw new IllegalArgumentException("symbol name is null or empty");
        }
        if (fn == null) {
            throw new NullPointerException("host function is null");
        }
        checkHostSignature(signature);
        int rc = TinycNative.nativeAddSymbol(state, name, signature, fn);
        if (rc == -3) {
            throw new TinycException("addSymbol(" + name + "): host symbol table is full ("
                    + MAX_HOST_SYMBOLS + " slots, shared by all sessions)");
        }
        if (rc == -2) {
            throw new TinycException("addSymbol(" + name + "): unsupported signature "
                    + signature);
        }
        checkResult("addSymbol(" + name + ")", rc == 0 ? 0 : -1);
        hostFunctions.add(fn);
        hostSymbolRegistered = true;
    }

    private static void checkHostSignature(String signature) {
        String bad = "unsupported host signature: " + signature
                + " (format <ret>(<params>); types i=int, l=long, d=double,"
                + " ret may also be v=void; at most 3 params)";
        if (signature == null) {
            throw new IllegalArgumentException(bad);
        }
        int open = signature.indexOf('(');
        if (open != 1 || !signature.endsWith(")")
                || signature.length() > 6) {
            throw new IllegalArgumentException(bad);
        }
        char ret = signature.charAt(0);
        if (ret != 'v' && ret != 'i' && ret != 'l' && ret != 'd') {
            throw new IllegalArgumentException(bad);
        }
        for (int i = 2; i < signature.length() - 1; i++) {
            char p = signature.charAt(i);
            if (p != 'i' && p != 'l' && p != 'd') {
                throw new IllegalArgumentException(bad);
            }
        }
    }

    // ---- 编译 ----

    /** 对应 tcc_compile_string：直接编译内存中的源码。失败抛 TinycException。 */
    public void compileString(String source) {
        checkOpen();
        applySysrootIfNeeded();
        checkResult("tcc_compile_string", TinycNative.nativeCompileString(state, source));
    }

    /** 编译一个源文件，等价于对该文件调 tcc_add_file。失败抛 TinycException。 */
    public void compileFile(String filename) {
        checkOpen();
        applySysrootIfNeeded();
        checkResult("tcc_add_file(" + filename + ")", TinycNative.nativeAddFile(state, filename));
    }

    // ---- 链接与输出 ----

    /**
     * 对应 tcc_output_file：把产物（exe / dll / obj）落成文件。调用前不要 relocate。
     * 本会话注册过宿主符号（{@link #addSymbol}）时拒绝：宿主符号是本
     * 进程的地址，只在进程内运行成立，写进文件即成写死的失效地址。
     */
    public void outputFile(String filename) {
        checkOpen();
        if (hostSymbolRegistered) {
            throw new TinycException("outputFile is not supported after addSymbol: "
                    + "host symbols are addresses in this process and resolve only "
                    + "for in-process execution (relocate/run); a written file "
                    + "would bake this process's addresses into the output");
        }
        applySysrootIfNeeded();
        TinycComponents.clearSvcFetchError();
        int rc = TinycNative.nativeOutputFile(state, filename);
        if (rc == -1) {
            // 链接因服务镜像取不到而失败时，提供者存下的获取错误
            // （点名组件、URL 与手动步骤）才是可操作的诊断，以它
            // 抛出而不是只报 tcc_output_file failed。
            String svcErr = TinycComponents.takeSvcFetchError();
            if (svcErr != null) {
                throw new TinycException(svcErr);
            }
        }
        checkResult("tcc_output_file", rc);
    }

    /** 对应 tcc_relocate：完成重定位，之后可用 getSymbol 取符号。 */
    public void relocate() {
        checkOpen();
        applySysrootIfNeeded();
        checkResult("tcc_relocate", TinycNative.nativeRelocate(state));
    }

    /** 对应 tcc_get_symbol：返回符号地址，未找到返回 0。需先 relocate。 */
    public long getSymbol(String name) {
        checkOpen();
        return TinycNative.nativeGetSymbol(state, name);
    }

    /**
     * 对应 tcc_run：在本进程内运行已编译程序的 main，返回它的返回值。
     * 目标程序的 exit 与崩溃归宿主进程，见类注释。
     */
    public int run(String programName, String... progArgs) {
        checkOpen();
        applySysrootIfNeeded();
        return TinycNative.nativeRun(state, TinycArgs.forRun(programName, progArgs));
    }

    /**
     * 对应 tcc_run_mode：带模式参数运行已编译程序的 main，返回终止
     * 状态 {@link RunStatus}；{@link #run} 保留原语义不动。
     *
     * <p>模式 {@code "in-process"} 与 run 相同：程序在本进程内运行，
     * 崩溃与宿主同归于尽。模式 {@code "subprocess"}：父进程完成编译
     * 与重定位后 fork，子进程跳入 guest 入口，父进程 waitpid 拿真实
     * 终止状态（退出码或杀死它的信号），宿主存活。子进程与父进程同
     * UID 同权限，不是安全沙箱。编译产物只存在于本进程内存里、没有
     * 可交接的文件形态，所以本接口的子进程模式就是 fork 形态；
     * 独立进程组件（{@code android:process}）形态在装载器面上，见
     * {@link TinycImage} 的 {@code "subprocess"} 模式。</p>
     */
    public RunStatus runMode(String mode, String programName, String... progArgs) {
        checkOpen();
        applySysrootIfNeeded();
        long packed = TinycNative.nativeRunMode(
                state, RunStatus.parseMode(mode),
                TinycArgs.forRun(programName, progArgs));
        if (packed == -1L) {
            throw new TinycException(
                    "run failed: the program could not be launched");
        }
        return RunStatus.decode(packed);
    }

    // ---- main 入口（命令行语义） ----

    /**
     * 以命令行语义运行一次完整编译，对应 tinyc_main(argc, argv)。
     * args 是 argv[1] 起的用户参数，argv[0] 由本层填双形态文件真实路径
     * （规格 4.3 第 2 条，经 TinycAssets.init 时记录；未初始化时退化为 "tinyc"）。
     * 返回退出码：0 成功，非 0 失败——本方法不抛异常表达编译失败。
     * 全进程串行：多线程同时调用会互相等待。
     */
    public static int runCli(String... args) {
        TinycNative.ensureLoaded();
        String[] argv = TinycArgs.forMain(kernelPath, args);
        TinycArgs.requireNoNulls(argv);
        synchronized (CLI_LOCK) {
            TinycComponents.clearSvcFetchError();
            int rc = TinycNative.nativeRunCli(argv);
            surfaceSvcFetchError(rc, null);
            return rc;
        }
    }

    /** 带 IO 的 runCli：输出走给定 IO 而不是默认 stdio（规格第 6 节）。io 为 null 时同 runCli。 */
    public static int runCli(TinycIO io, String... args) {
        if (io == null) {
            return runCli(args);
        }
        TinycNative.ensureLoaded();
        String[] argv = TinycArgs.forMain(kernelPath, args);
        TinycArgs.requireNoNulls(argv);
        synchronized (CLI_LOCK) {
            TinycComponents.clearSvcFetchError();
            int rc = TinycNative.nativeRunCliWithIO(argv, io);
            surfaceSvcFetchError(rc, io);
            return rc;
        }
    }

    /**
     * 编译失败且服务镜像提供者存下过获取错误时，把该错误（点名组件、
     * URL 与手动步骤）写到诊断通道：无 IO 时走进程 stderr，有 IO 时
     * 走 {@code io.writeErr}，与编译器自身的诊断同道。
     */
    private static void surfaceSvcFetchError(int rc, TinycIO io) {
        if (rc == 0) {
            TinycComponents.clearSvcFetchError();
            return;
        }
        String svcErr = TinycComponents.takeSvcFetchError();
        if (svcErr == null) {
            return;
        }
        if (io == null) {
            System.err.println(svcErr);
        } else {
            try {
                io.writeErr((svcErr + "\n").getBytes(
                        java.nio.charset.StandardCharsets.UTF_8));
            } catch (java.io.IOException ignored) {
                // 诊断通道本身写失败时不再叠加异常
            }
        }
    }

    /** 由 TinycAssets.init 调用，记录双形态文件路径供 runCli 填 argv[0]。 */
    static void setKernelPath(String path) {
        kernelPath = path;
    }

    /** 当前记录的双形态文件路径，未初始化时为 null。 */
    public static String getKernelPath() {
        return kernelPath;
    }

    // ---- 生命周期 ----

    /** 对应 tcc_delete。重复调用无副作用。 */
    @Override
    public void close() {
        if (state != 0) {
            long s = state;
            state = 0;
            TinycNative.nativeDelete(s);
            io = null;
            errorListener = null;
            hostFunctions.clear();
        }
    }
}
