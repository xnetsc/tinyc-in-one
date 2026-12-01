package com.tinyc;

/**
 * 用户态装载器装入的可执行映像（ELF），对应 libtcc 的
 * {@code tinyc_image_*} 接口。映像由装载器自己映射、重定位、绑定后
 * 运行，不经系统装载器、不从磁盘执行文件——Android 上 targetSdk 29+
 * 的应用无法 exec 落盘的可执行文件，装载器绕开的正是这条限制。
 *
 * <p>只支持位置无关映像（ET_DYN）；映像旁边的依赖由装载器递归装入，
 * 其余依赖取自运行进程。用完必须 {@link #close()}。</p>
 *
 * <p>运行模式（见 {@link #run}）：{@code "in-process"} 在本进程内
 * 运行，崩溃与宿主同归于尽。{@code "subprocess"} 在独立进程里运行：
 * AAR 声明的 {@code TinycRunnerService}
 * （{@code android:process=":tinyc_runner"}，与应用同 UID 同权限，
 * 不是安全沙箱）装入同一映像并运行，本进程只收到真实终止状态
 * （退出码或信号）。该模式需要一个 Context：应用须先调一次
 * {@code TinycAssets.init(context)}（它注册 application Context）
 * 或 {@link TinycRunnerClient#install(android.content.Context)}；
 * 未注册时指名报错，不会静默改在本进程或 fork 子进程里跑。</p>
 *
 * <p>交接形态：文件装入的映像按其路径交给 runner 进程在运行时
 * 装入（路径在运行期间须保持有效）；内存装入的映像字节会被本类
 * 留存一份，运行时经应用私有目录的交接文件送过去。</p>
 */
public final class TinycImage implements AutoCloseable {

    private long image;
    private boolean closed;
    private final String filePath;    // 文件装入时非 null
    private final byte[] memoryBytes; // 内存装入时非 null（交接留存）
    private final String name;        // 诊断标签，可为 null

    private TinycImage(long image, String filePath, byte[] memoryBytes,
                       String name) {
        this.image = image;
        this.filePath = filePath;
        this.memoryBytes = memoryBytes;
        this.name = name;
    }

    /** 从文件装入一个可执行映像。 */
    public static TinycImage load(String path) {
        TinycNative.ensureLoaded();
        long img = TinycNative.nativeImageLoad(path);
        if (img == 0) {
            throw new TinycException("cannot load image " + path + ": "
                    + TinycNative.nativeImageLastError());
        }
        return new TinycImage(img, path, null, null);
    }

    /** 从字节数组装入一个可执行映像；name 只作诊断标签。字节会被留存一份，供子进程模式交接。 */
    public static TinycImage loadMemory(byte[] data, String name) {
        TinycNative.ensureLoaded();
        long img = TinycNative.nativeImageLoadMemory(data, name);
        if (img == 0) {
            throw new TinycException("cannot load image from memory: "
                    + TinycNative.nativeImageLastError());
        }
        return new TinycImage(img, null, data.clone(), name);
    }

    /**
     * 以给定模式运行映像入口，返回终止状态（语义见 {@link RunStatus}
     * 与类注释）。args 的第一个元素是映像的 argv[0]。
     *
     * <p>{@code "subprocess"} 模式下映像在 runner 进程里装入并运行，
     * 本进程的映像句柄不参与；运行的 argv 与本进程内运行完全一致地
     * 传过去。runner 进程在运行期间死亡且没能回报状态时抛
     * TinycException 指名「状态未知」，不编造状态。</p>
     */
    public RunStatus run(String mode, String... args) {
        if (closed) {
            throw new IllegalStateException("image already closed");
        }
        int m = RunStatus.parseMode(mode);
        String[] argv = args != null ? args : new String[0];
        if (m == RunStatus.SUBPROCESS) {
            return TinycRunner.runImageSubprocess(
                    TinycNative.loadedTargetOrNull(), filePath, memoryBytes,
                    argv);
        }
        long packed = TinycNative.nativeImageRun(image, m, argv);
        if (packed == -1L) {
            throw new TinycException("image run failed: "
                    + TinycNative.nativeImageLastError());
        }
        return RunStatus.decode(packed);
    }

    /** 映像导出符号的地址；没有该符号返回 0。地址只在本进程内有意义。 */
    public long symbol(String name) {
        if (closed) {
            throw new IllegalStateException("image already closed");
        }
        return TinycNative.nativeImageSymbol(image, name);
    }

    @Override
    public void close() {
        if (closed) {
            return;
        }
        closed = true;
        if (image != 0) {
            TinycNative.nativeImageFree(image);
            image = 0;
        }
    }

    @Override
    public String toString() {
        return "TinycImage(" + (filePath != null ? filePath
                : "memory:" + (name != null ? name : "unnamed")) + ")";
    }
}
