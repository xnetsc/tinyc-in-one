package com.tinyc;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.UUID;

/**
 * 映像子进程模式的进程间交接层（不依赖 android.*，可在 JVM 上测试）。
 *
 * <p>安卓上 {@link TinycImage} 的 {@code "subprocess"} 模式在一个独立
 * 进程里运行映像：AAR 声明的 {@code TinycRunnerService}
 * （{@code android:process=":tinyc_runner"}，与应用同 UID 同权限，
 * 不是安全沙箱）。调用方进程与 runner 进程之间只经两样东西交接：
 * 应用私有目录里的一个交接目录（映像文件与请求文件都放文件里，绕开
 * Binder 约 1MB 的事务上限），以及 Binder 本身——Binder 只传交接
 * 目录的路径这一个字符串，回来只带打包后的终止状态这一个标量。</p>
 *
 * <p>本类持有进程级注册的 {@link Bridge}（由
 * {@link TinycRunnerClient#install(android.content.Context)} 或
 * {@code TinycAssets.init} 注册）。没有注册 Bridge 时 subprocess
 * 映像运行直接指名报错，不静默降级到进程内或 fork 形态。</p>
 */
public final class TinycRunner {

    private TinycRunner() { }

    /**
     * 通往 runner 进程的桥。实现由 TinycRunnerClient 提供（需要
     * android.content.Context）；测试可装假实现验证分发逻辑。
     *
     * <p>{@code imageFilePath} 与 {@code imageBytes} 恰有一个非 null：
     * 文件装入的映像传其路径（runner 在自己进程里按路径装入），
     * 内存装入的映像传其字节（实现方负责先落成交接文件再把路径
     * 写进请求）。</p>
     */
    public interface Bridge {
        RunStatus runImage(String targetTriple, String imageFilePath,
                           byte[] imageBytes, String[] argv);
    }

    private static volatile Bridge bridge;

    /** 注册 Bridge（TinycRunnerClient.install 调用）。重复注册以最后一次为准。 */
    static void installBridge(Bridge b) {
        bridge = b;
    }

    /** 当前是否已注册 Bridge（即是否已有 Context 可用）。 */
    static boolean hasBridge() {
        return bridge != null;
    }

    /** 未注册 Context 时的指名错误，全路径共用这一句。 */
    static final String NO_CONTEXT_MESSAGE =
            "subprocess image runs on Android execute in a separate process"
            + " (android:process) and need a Context: call"
            + " TinycAssets.init(context) once before running (it registers"
            + " the application Context), or TinycRunnerClient.install(context)";

    /**
     * TinycImage 的 subprocess 分发点。targetTriple 是调用方进程已加载
     * 的目标（runner 进程按它加载同一个目标的 .so）。
     */
    static RunStatus runImageSubprocess(String targetTriple,
                                        String imageFilePath,
                                        byte[] imageBytes,
                                        String[] argv) {
        Bridge b = bridge;
        if (b == null) {
            throw new TinycException(NO_CONTEXT_MESSAGE);
        }
        if ((imageFilePath == null) == (imageBytes == null)) {
            throw new IllegalArgumentException(
                    "exactly one of imageFilePath / imageBytes must be set");
        }
        return b.runImage(targetTriple, imageFilePath, imageBytes,
                argv != null ? argv : new String[0]);
    }

    // ---- 交接目录与请求文件 ----

    /** 一次运行的交接目录名：全进程唯一，多次运行互不干扰。 */
    static String newHandoffDirName() {
        return "run-" + UUID.randomUUID().toString();
    }

    /** 请求文件在交接目录里的固定名字。 */
    static final String REQUEST_FILE_NAME = "request";

    /** 内存映像落成交接文件时的固定名字。 */
    static final String IMAGE_FILE_NAME = "image.bin";

    /** runner 开始处理后在交接目录里留下的标记，清理时据此避让在途运行。 */
    static final String CLAIMED_FILE_NAME = "claimed";

    /** 一次运行要交给 runner 的全部内容（都在请求文件里，Binder 不经手）。 */
    static final class Request {
        final String targetTriple;
        final String imagePath;
        final String[] argv;

        Request(String targetTriple, String imagePath, String[] argv) {
            this.targetTriple = targetTriple;
            this.imagePath = imagePath;
            this.argv = argv;
        }
    }

    private static final int REQUEST_MAGIC = 0x54435251; // "TCRQ"
    private static final int REQUEST_VERSION = 1;
    private static final int MAX_ARGC = 4096;
    private static final int MAX_STRING_BYTES = 1 << 20;

    /**
     * 请求文件格式：魔数、版本，然后目标 triple、映像路径、argc 与
     * 每个 argv 串，字符串一律是 4 字节长度 + UTF-8 字节（不用
     * writeUTF 的 64KB 上限与 modified UTF-8）。
     */
    static void writeRequest(OutputStream out, Request req) throws IOException {
        DataOutputStream d = new DataOutputStream(out);
        d.writeInt(REQUEST_MAGIC);
        d.writeInt(REQUEST_VERSION);
        writeString(d, req.targetTriple);
        writeString(d, req.imagePath);
        d.writeInt(req.argv.length);
        for (String a : req.argv) {
            writeString(d, a);
        }
        d.flush();
    }

    static Request readRequest(InputStream in) throws IOException {
        DataInputStream d = new DataInputStream(in);
        if (d.readInt() != REQUEST_MAGIC) {
            throw new IOException("not a tinyc runner request file");
        }
        int version = d.readInt();
        if (version != REQUEST_VERSION) {
            throw new IOException("unsupported runner request version " + version);
        }
        String triple = readString(d);
        String imagePath = readString(d);
        int argc = d.readInt();
        if (argc < 0 || argc > MAX_ARGC) {
            throw new IOException("runner request argc out of range: " + argc);
        }
        String[] argv = new String[argc];
        for (int i = 0; i < argc; i++) {
            argv[i] = readString(d);
        }
        return new Request(triple, imagePath, argv);
    }

    private static void writeString(DataOutputStream d, String s) throws IOException {
        byte[] b = (s == null ? "" : s).getBytes(StandardCharsets.UTF_8);
        d.writeInt(b.length);
        d.write(b);
    }

    private static String readString(DataInputStream d) throws IOException {
        int n = d.readInt();
        if (n < 0 || n > MAX_STRING_BYTES) {
            throw new IOException("runner request string length out of range: " + n);
        }
        byte[] b = new byte[n];
        d.readFully(b);
        return new String(b, StandardCharsets.UTF_8);
    }
}
