package com.tinyc;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.os.Build;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;

import java.io.File;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;

/**
 * {@link TinycRunner.Bridge} 的安卓实现：把一次映像子进程运行架在
 * {@code bindService} 上同步完成。本类依赖 android.*，与
 * {@link TinycAssets}、{@link TinycRunnerService} 同列；其余包内类
 * 保持 JVM 纯净。
 *
 * <p>同步语义：调用线程阻塞在绑定等待上（上限
 * {@link #BIND_TIMEOUT_MS} 毫秒，超时指名报错），绑定成功后一次
 * 同步 Binder 事务等 runner 跑完并回传状态——{@code run} 在所有
 * 平台上都是同步调用，这里不改变这一点。绑定回调在 API 28+ 走
 * 本类自己的后台执行器，不占应用主线程，所以从主线程调用也不会
 * 死锁；API 24–27 无此重载，回调落在主线程，从主线程调用会等到
 * 超时报错（指名），请从后台线程调用。</p>
 *
 * <p>交接与清理：每次运行在应用私有目录
 * {@code filesDir/tinyc/runner-handoff/run-<uuid>/} 里建独立交接
 * 目录，请求文件（与内存映像的落盘副本）放里面，Binder 只传目录
 * 路径。运行结束（无论成败）在 finally 里解绑并删目录。本进程在
 * 途的目录登记在 {@link #ACTIVE} 里，清理不碰；别的过程留下的
 * 孤儿目录在每次运行前顺带清扫（未被 runner 领取且超过
 * {@link #STALE_MS} 的、或已被领取但超过 {@link #CLAIMED_STALE_MS}
 * 的才删）。</p>
 */
public final class TinycRunnerClient implements TinycRunner.Bridge {

    /** 绑定等待上限：超过即指名报错，不无限等。 */
    static final long BIND_TIMEOUT_MS = 30_000;

    /** 未被 runner 领取的交接目录超过这个时长视为孤儿。 */
    private static final long STALE_MS = 60_000;

    /** 已被领取的交接目录超过这个时长视为孤儿（在途运行的目录有 ACTIVE 与 claimed 双重避让，这个上限只兜进程被杀的情形）。 */
    private static final long CLAIMED_STALE_MS = 24L * 60 * 60 * 1000;

    private static final String HANDOFF_ROOT = "tinyc/runner-handoff";

    /** 本进程在途运行的交接目录绝对路径，清理避让用。 */
    private static final Set<String> ACTIVE = ConcurrentHashMap.newKeySet();

    /** 绑定回调执行器（API 28+）：专用后台线程，不占主线程。 */
    private static final ExecutorService BIND_EXECUTOR =
            Executors.newSingleThreadExecutor(r -> {
                Thread t = new Thread(r, "tinyc-runner-bind");
                t.setDaemon(true);
                return t;
            });

    private final Context appContext;

    private TinycRunnerClient(Context appContext) {
        this.appContext = appContext;
    }

    /**
     * 注册 runner 桥：保存 application Context 并装上 Bridge。
     * {@code TinycAssets.init} 会自动调用；不走 TinycAssets 的应用
     * 可直接调本方法满足 {@link TinycImage} 子进程模式的 Context
     * 契约。重复调用无副作用。
     */
    public static void install(Context context) {
        if (context == null) {
            throw new NullPointerException("context == null");
        }
        TinycRunner.installBridge(
                new TinycRunnerClient(context.getApplicationContext()));
    }

    @Override
    public RunStatus runImage(String targetTriple, String imageFilePath,
                              byte[] imageBytes, String[] argv) {
        File root = new File(appContext.getFilesDir(), HANDOFF_ROOT);
        sweepStale(root);
        File dir = new File(root, TinycRunner.newHandoffDirName());
        String key = dir.getAbsolutePath();
        ACTIVE.add(key);
        try {
            if (!dir.mkdirs()) {
                throw new TinycException("subprocess image run: cannot create"
                        + " handoff directory " + dir);
            }
            String effectiveImagePath = imageFilePath;
            if (imageBytes != null) {
                File imageFile = new File(dir, TinycRunner.IMAGE_FILE_NAME);
                try (OutputStream out = new FileOutputStream(imageFile)) {
                    out.write(imageBytes);
                }
                effectiveImagePath = imageFile.getAbsolutePath();
            }
            File requestFile = new File(dir, TinycRunner.REQUEST_FILE_NAME);
            try (OutputStream out = new FileOutputStream(requestFile)) {
                TinycRunner.writeRequest(out, new TinycRunner.Request(
                        targetTriple, effectiveImagePath, argv));
            }
            return bindAndRun(dir);
        } catch (TinycException e) {
            throw e;
        } catch (Exception e) {
            throw new TinycException("subprocess image run: handoff failed: " + e);
        } finally {
            ACTIVE.remove(key);
            deleteTree(dir);
        }
    }

    /** 绑定 runner 服务并同步等它跑完。dir 是本次运行的交接目录。 */
    private RunStatus bindAndRun(File dir) {
        Intent intent = new Intent(appContext, TinycRunnerService.class);
        CountDownLatch connected = new CountDownLatch(1);
        IBinder[] binderBox = new IBinder[1];
        boolean[] disconnectedBox = new boolean[1];
        ServiceConnection conn = new ServiceConnection() {
            @Override
            public void onServiceConnected(ComponentName name, IBinder service) {
                binderBox[0] = service;
                connected.countDown();
            }

            @Override
            public void onServiceDisconnected(ComponentName name) {
                // 事务进行中的断开由 transact 的 RemoteException 报告；
                // 这里只负责唤醒还在等绑定的调用方。
                disconnectedBox[0] = true;
                connected.countDown();
            }
        };
        boolean bindRequested;
        // 带 Executor 的 bindService 重载是 API 29 才有的：把关必须
        // >= 29，写成 28 时 API 28 设备会走进不存在的方法。本调用
        // 是 build.sh jvm-test 的 minSdk API 级别检查里唯一的
        // allowlist 条目（按成员签名列明，靠本把关成立），改动
        // 任一侧时另一侧必须同步核对（见 check_api_level.py）。
        if (Build.VERSION.SDK_INT >= 29) {
            bindRequested = appContext.bindService(
                    intent, Context.BIND_AUTO_CREATE, BIND_EXECUTOR, conn);
        } else {
            bindRequested = appContext.bindService(
                    intent, conn, Context.BIND_AUTO_CREATE);
        }
        if (!bindRequested) {
            throw new TinycException("subprocess image run: cannot bind to"
                    + " com.tinyc.TinycRunnerService - the AAR's runner"
                    + " service is not in the merged app manifest");
        }
        try {
            try {
                connected.await(BIND_TIMEOUT_MS, TimeUnit.MILLISECONDS);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new TinycException("subprocess image run: interrupted"
                        + " while waiting for the runner process to bind");
            }
            // await 返回后看结果：binder 到手即继续（哪怕刚好压着超时线），
            // 没到手按断开/超时分别指名。
            IBinder binder = binderBox[0];
            if (binder == null) {
                if (disconnectedBox[0]) {
                    throw new TinycException("subprocess image run: the runner"
                            + " process (com.tinyc.TinycRunnerService,"
                            + " android:process=\":tinyc_runner\") disconnected"
                            + " before the binding completed");
                }
                throw new TinycException("subprocess image run: timed out after "
                        + BIND_TIMEOUT_MS + " ms waiting for the runner process"
                        + " (com.tinyc.TinycRunnerService,"
                        + " android:process=\":tinyc_runner\") to bind");
            }
            Parcel data = Parcel.obtain();
            Parcel reply = Parcel.obtain();
            try {
                data.writeInterfaceToken(TinycRunnerService.DESCRIPTOR);
                data.writeString(dir.getAbsolutePath());
                try {
                    binder.transact(TinycRunnerService.TRANSACTION_RUN_IMAGE,
                            data, reply, 0);
                } catch (RemoteException e) {
                    // 含 DeadObjectException：runner 进程在运行期间死亡，
                    // 终止状态无从得知，如实报错而不是编造状态。
                    throw new TinycException("subprocess image run: the runner"
                            + " process died while the image was running; the"
                            + " program's termination status is unknown (" + e + ")");
                }
                reply.readException();
                int kind = reply.readInt();
                if (kind == TinycRunnerService.REPLY_STATUS) {
                    return RunStatus.decode(reply.readLong());
                }
                throw new TinycException("subprocess image run: runner process"
                        + " failed: " + reply.readString());
            } finally {
                data.recycle();
                reply.recycle();
            }
        } finally {
            try {
                appContext.unbindService(conn);
            } catch (IllegalArgumentException ignored) {
                // 服务已不在绑定表里（进程死亡等），无事可做。
            }
        }
    }

    /**
     * 清扫孤儿交接目录：不在本进程 ACTIVE 里、未被领取且超过
     * STALE_MS、或已被领取但超过 CLAIMED_STALE_MS 的才删。在途
     * 运行的目录（ACTIVE 或新鲜 claimed）一律不碰。
     */
    private static void sweepStale(File root) {
        File[] dirs = root.listFiles();
        if (dirs == null) {
            return;
        }
        long now = System.currentTimeMillis();
        for (File d : dirs) {
            if (!d.isDirectory() || ACTIVE.contains(d.getAbsolutePath())) {
                continue;
            }
            long age = now - d.lastModified();
            boolean claimed = new File(d, TinycRunner.CLAIMED_FILE_NAME).exists();
            if (claimed ? age > CLAIMED_STALE_MS : age > STALE_MS) {
                deleteTree(d);
            }
        }
    }

    private static void deleteTree(File f) {
        if (f == null || !f.exists()) {
            return;
        }
        File[] children = f.listFiles();
        if (children != null) {
            for (File c : children) {
                deleteTree(c);
            }
        }
        // 删不掉不报错：可能正被 runner 收尾，下轮清扫会再处理。
        f.delete();
    }
}
