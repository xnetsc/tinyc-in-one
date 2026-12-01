package com.tinyc;

import android.app.Service;
import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/**
 * 映像子进程模式的 runner 组件：AAR 在 manifest 里声明为
 * {@code android:process=":tinyc_runner"}、{@code exported=false}
 * 的私有 Service，合并进消费方应用后由 {@link TinycRunnerClient}
 * 绑定。它与应用同 UID 同权限，作用是崩溃/退出隔离，不是安全
 * 沙箱。
 *
 * <p>一次运行的交接全在文件里：调用方把请求文件（目标 triple、
 * 映像路径、argv）放进应用私有目录的交接目录，Binder 只传目录
 * 路径。本进程读请求、按 triple 加载同一个目标的 .so、用用户态
 * 装载器装入映像，再以原生子进程模式（本进程内 fork + waitpid）
 * 运行：guest 崩溃死在 fork 子进程里，本进程存活并把真实终止
 * 状态（退出码或信号，与 native fork 路逐字一致）打包回 Binder
 * 答复。若本进程自身在运行期间死亡，调用方收到的是「状态未知」
 * 的指名错误，不会编造状态。</p>
 *
 * <p>Binder 线程只做分发：实际运行在工作线程池里执行，多个调用
 * 可并行（各自独立的交接目录与映像句柄）。本进程与一切进程一
 * 样只能加载一个目标的 .so：与首个请求不同 triple 的请求指名
 * 报错。</p>
 */
public final class TinycRunnerService extends Service {

    static final String DESCRIPTOR = "com.tinyc.TinycRunnerService";
    static final int TRANSACTION_RUN_IMAGE = IBinder.FIRST_CALL_TRANSACTION;
    static final int REPLY_STATUS = 0;
    static final int REPLY_ERROR = 1;

    private final ExecutorService workers =
            Executors.newCachedThreadPool(r -> {
                Thread t = new Thread(r, "tinyc-runner-worker");
                t.setDaemon(true);
                return t;
            });

    private final IBinder binder = new Binder() {
        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply,
                                     int flags) {
            if (code != TRANSACTION_RUN_IMAGE) {
                return false;
            }
            data.enforceInterface(DESCRIPTOR);
            String dirPath = data.readString();
            try {
                Future<Result> future =
                        workers.submit(() -> execute(new File(dirPath)));
                Result result = future.get();
                reply.writeNoException();
                if (result.error != null) {
                    reply.writeInt(REPLY_ERROR);
                    reply.writeString(result.error);
                } else {
                    reply.writeInt(REPLY_STATUS);
                    reply.writeLong(result.packedStatus);
                }
            } catch (Throwable t) {
                // onTransact 里绝不能抛：抛出去会杀死本进程，
                // 调用方就只能看到进程死亡。一律转成错误答复。
                try {
                    reply.writeNoException();
                    reply.writeInt(REPLY_ERROR);
                    reply.writeString("runner internal failure: " + t);
                } catch (Throwable ignored) {
                    // 答复都写不出去时无事可做，调用方会从事务失败得知。
                }
            }
            return true;
        }
    };

    @Override
    public IBinder onBind(Intent intent) {
        return binder;
    }

    /** 一次运行的结果：packedStatus 与 error 恰有一个有效。 */
    private static final class Result {
        final long packedStatus;
        final String error;

        private Result(long packedStatus, String error) {
            this.packedStatus = packedStatus;
            this.error = error;
        }

        static Result status(long packed) {
            return new Result(packed, null);
        }

        static Result error(String message) {
            return new Result(0, message);
        }
    }

    /** 在工作线程上执行一次运行：读请求、装映像、子进程模式运行。 */
    private Result execute(File dir) {
        try {
            // 先落 claimed 标记：调用方的孤儿清扫据此避让在途运行。
            try (FileOutputStream claimed = new FileOutputStream(
                    new File(dir, TinycRunner.CLAIMED_FILE_NAME))) {
                claimed.write(1);
            }
            TinycRunner.Request request;
            try (InputStream in = new FileInputStream(
                    new File(dir, TinycRunner.REQUEST_FILE_NAME))) {
                request = TinycRunner.readRequest(in);
            }
            try {
                TinycNative.ensureLoaded(request.targetTriple);
            } catch (IllegalStateException e) {
                return Result.error(e.getMessage());
            }
            long image = TinycNative.nativeImageLoad(request.imagePath);
            if (image == 0) {
                return Result.error("cannot load image " + request.imagePath
                        + ": " + TinycNative.nativeImageLastError());
            }
            try {
                long packed = TinycNative.nativeImageRun(
                        image, RunStatus.SUBPROCESS, request.argv);
                if (packed == -1L) {
                    return Result.error("image run failed: "
                            + TinycNative.nativeImageLastError());
                }
                return Result.status(packed);
            } finally {
                TinycNative.nativeImageFree(image);
            }
        } catch (Throwable t) {
            return Result.error("runner failure: " + t);
        }
    }
}
