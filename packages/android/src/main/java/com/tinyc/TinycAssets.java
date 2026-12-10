package com.tinyc;

import android.content.Context;
import android.content.res.AssetManager;
import android.os.Build;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * AAR 内置数据的初始化：assets 里的 toolchain / sysroot 不是真实文件，
 * TCC 读不了，首次使用时解压到应用 filesDir 下按版本分目录（规格 7.4）。
 *
 * <p>依赖 android.* 的类只有本类与映像 runner 的
 * {@link TinycRunnerClient}、{@link TinycRunnerService}，其余类可在
 * JVM 上独立编译与测试。本类的 {@link #init} 同时把 application
 * Context 注册给 runner：{@link TinycImage} 的子进程模式靠它绑定
 * 独立进程组件，未注册时指名报错。</p>
 *
 * <p>典型用法（在 Application 或首个使用点调一次）：</p>
 * <pre>{@code
 * TinycAssets.Paths paths = TinycAssets.init(context);
 * try (Tinyc t = Tinyc.create(paths)) { ... }
 * }</pre>
 *
 * <p>默认按设备 ABI 选目标（当前设备能运行的那个 android
 * triple）。要为别的目标编译，传目标 triple：</p>
 * <pre>{@code
 * TinycAssets.Paths paths = TinycAssets.init(context, "riscv64-linux-gnu");
 * }</pre>
 * <p>一个进程只能加载一个目标的 .so（JNI 方法按名解析，先生效者胜）：
 * 首次加载后换目标会抛 IllegalStateException，见
 * {@link TinycNative#ensureLoaded(String)}。</p>
 *
 * <p>轮 212 起 AAR 只随包设备 ABI 自目标的 toolchain / sysroot 与
 * 自目标 .so（jniLibs）；其余目标走组件：首次 init 时由
 * {@link TinycComponents} 从组件基址下载该目标的 compiler 组件
 * （.so）与 sysroot 组件、按 assets 里 packaging-manifest.json 的
 * sha256 校验、解压进 filesDir/tinyc-components 缓存，再映射成
 * 同形的 toolchain / sysroot 两棵树到本类惯用的版本目录下。</p>
 */
public final class TinycAssets {

    /** assets 解压版本号。assets 内容变化时在源码里改这个值（构建不改它，AAR 里的值与仓库一致），旧目录不覆盖、并行保留。 */
    public static final String ASSETS_VERSION = "5";

    /** AAR 内置的全部编译目标 triple（2 ABI x 12 目标共 24 份 .so）。 */
    public static final String[] TARGET_TRIPLES = {
        "x86_64-linux-gnu",
        "aarch64-linux-gnu",
        "riscv64-linux-gnu",
        "x86_64-w64-mingw32",
        "aarch64-linux-android",
        "x86_64-linux-android",
        "arm64-apple-darwin",
        "x86_64-apple-darwin",
        "wasm32-wasi",
        "x86_64-none",
        "aarch64-none",
        "riscv64-none",
    };

    /** 该 triple 是否为 AAR 内置的编译目标。 */
    public static boolean isSupportedTarget(String triple) {
        if (triple == null) {
            return false;
        }
        for (String t : TARGET_TRIPLES) {
            if (t.equals(triple)) {
                return true;
            }
        }
        return false;
    }

    /** 该目标的 .so 文件名：triple 里的 '-' 换成 '_'，以便 loadLibrary。 */
    public static String soNameForTriple(String triple) {
        return "libtinyc-" + triple.replace('-', '_') + ".so";
    }

    private static final String ROOT_DIR_NAME = "tinyc";

    private TinycAssets() { }

    /** 解压后的路径集合。 */
    public static final class Paths {
        /** 解压根目录：filesDir/tinyc/&lt;version&gt;/&lt;triple&gt; */
        public final File rootDir;
        /** 目标 triple，如 aarch64-linux-android */
        public final String triple;
        /** toolchain 目录：TCC 自带头与 libtcc1.a，作为 tcc_set_lib_path 的值 */
        public final File toolchainDir;
        /** sysroot 目录：其下 include/ 与 lib/ 是系统头与系统库 */
        public final File sysrootDir;

        Paths(File rootDir, String triple, File toolchainDir, File sysrootDir) {
            this.rootDir = rootDir;
            this.triple = triple;
            this.toolchainDir = toolchainDir;
            this.sysrootDir = sysrootDir;
        }
    }

    /** 当前设备首选 ABI 对应的目标 triple。 */
    public static String tripleForCurrentAbi() {
        String abi = (Build.SUPPORTED_ABIS != null && Build.SUPPORTED_ABIS.length > 0)
                ? Build.SUPPORTED_ABIS[0] : "arm64-v8a";
        return tripleForAbi(abi);
    }

    static String tripleForAbi(String abi) {
        switch (abi) {
            case "arm64-v8a":
                return "aarch64-linux-android";
            case "armeabi-v7a":
                return "arm-linux-androideabi";
            case "x86_64":
                return "x86_64-linux-android";
            case "x86":
                return "i686-linux-android";
            default:
                return "aarch64-linux-android";
        }
    }

    /**
     * 初始化：把当前 ABI 对应 triple 的 toolchain 与 sysroot 从 assets 解压到
     * filesDir（已解压且标记完整时直接复用），记录双形态文件路径供
     * {@link Tinyc#runCli(String...)} 填 argv[0]，返回路径集合。
     */
    public static Paths init(Context context) throws IOException {
        return init(context, tripleForCurrentAbi());
    }

    /**
     * 按目标初始化。设备 ABI 自目标走 assets 解压（随包内容，离线
     * 可用）；其余目标走组件（见类注释与 {@link TinycComponents}）：
     * 下载、校验、解压、映射后从缓存文件加载 .so。两条路都记录
     * 双形态文件路径供 {@link Tinyc#runCli(String...)} 填 argv[0]。
     * triple 不在 {@link #TARGET_TRIPLES} 里时抛 IllegalArgumentException。
     * 一个进程只能选一个目标：首次加载后换目标抛 IllegalStateException。
     */
    public static Paths init(Context context, String targetTriple) throws IOException {
        if (!isSupportedTarget(targetTriple)) {
            throw new IllegalArgumentException(
                    "unsupported target triple: " + targetTriple);
        }
        if (!targetTriple.equals(tripleForCurrentAbi())) {
            return initCross(context, targetTriple);
        }
        String triple = targetTriple;
        File base = new File(context.getFilesDir(), ROOT_DIR_NAME);
        File root = new File(new File(base, ASSETS_VERSION), triple);
        File toolchainDir = new File(root, "toolchain");
        File sysrootDir = new File(root, "sysroot");
        File marker = new File(root, ".extracted-" + ASSETS_VERSION);

        if (!marker.exists()) {
            AssetManager am = context.getAssets();
            extractTree(am, "toolchain/" + triple, toolchainDir);
            extractTree(am, "sysroot/" + triple, sysrootDir);
            // 标记最后写：中途被杀重启时会重新解压，不会把半成品当完整数据用
            try (OutputStream out = new FileOutputStream(marker)) {
                out.write(ASSETS_VERSION.getBytes("UTF-8"));
            }
        }

        String nativeDir = context.getApplicationInfo().nativeLibraryDir;
        if (nativeDir != null) {
            Tinyc.setKernelPath(new File(nativeDir, soNameForTriple(triple)).getAbsolutePath());
        }
        TinycNative.ensureLoaded(triple);
        // 注册 application Context 供 TinycImage 的子进程模式绑定
        // runner 组件（TinycRunnerClient 内部取 getApplicationContext，
        // 不持有 Activity）。
        TinycRunnerClient.install(context);
        return new Paths(root, triple, toolchainDir, sysrootDir);
    }

    /**
     * 交叉目标初始化（轮 212 组件路径）：读 assets 里的
     * packaging-manifest.json，经 {@link TinycComponents} 备齐该
     * 目标的 sysroot 组件并映射成 toolchain / sysroot 两棵树
     * （落在与 assets 路径相同的版本目录下），备齐 compiler 组件
     * 后从缓存文件加载 .so。
     */
    private static Paths initCross(Context context, String targetTriple)
            throws IOException {
        String json;
        try (InputStream in = context.getAssets()
                .open("packaging-manifest.json")) {
            json = new String(readAllBytes(in), java.nio.charset
                    .StandardCharsets.UTF_8);
        }
        TinycComponents.Manifest mf = TinycComponents.parseManifest(json);
        File cacheBase = new File(context.getFilesDir(),
                                  "tinyc-components");
        // 轮 213：注册组件运行时状态，供编译器缺服务镜像时经
        // tcc_set_svc_image_provider 回调按需取 svcimg 组件。
        TinycComponents.initComponentRuntime(mf, cacheBase);
        File base = new File(context.getFilesDir(), ROOT_DIR_NAME);
        File root = new File(new File(base, ASSETS_VERSION), targetTriple);
        File[] dirs = TinycComponents.mapTarget(mf, cacheBase,
                                                targetTriple, root);
        File so = TinycComponents.ensureCompilerSo(
                mf, cacheBase, tripleForCurrentAbi(), targetTriple);
        Tinyc.setKernelPath(so.getAbsolutePath());
        TinycNative.ensureLoadedFromFile(so, targetTriple);
        // 注册 application Context 供 TinycImage 的子进程模式绑定
        // runner 组件（与 assets 路径相同）。
        TinycRunnerClient.install(context);
        return new Paths(root, targetTriple, dirs[0], dirs[1]);
    }

    /** 读尽一个流的全部字节。手写循环：InputStream.readAllBytes 是
     * Java 9 API、安卓侧 API 34 才有，minSdk 24 的设备上不存在。 */
    private static byte[] readAllBytes(InputStream in) throws IOException {
        java.io.ByteArrayOutputStream bos =
                new java.io.ByteArrayOutputStream();
        byte[] buf = new byte[8192];
        int n;
        while ((n = in.read(buf)) != -1) {
            bos.write(buf, 0, n);
        }
        return bos.toByteArray();
    }

    /** 递归解压 assets 的一棵目录树到目标目录。assets 里只有占位文件时解出的也是占位布局。 */
    private static void extractTree(AssetManager am, String assetPath, File destDir)
            throws IOException {
        String[] children = am.list(assetPath);
        if (children == null || children.length == 0) {
            // 叶子：当作文件拷贝（也可能是空目录，open 会失败，忽略即可）
            copyAssetFile(am, assetPath, destDir);
            return;
        }
        if (!destDir.exists() && !destDir.mkdirs()) {
            throw new IOException("cannot create dir " + destDir);
        }
        for (String child : children) {
            extractTree(am, assetPath + "/" + child, new File(destDir, child));
        }
    }

    private static void copyAssetFile(AssetManager am, String assetPath, File destFile)
            throws IOException {
        File parent = destFile.getParentFile();
        if (parent != null && !parent.exists()) {
            parent.mkdirs();
        }
        try (InputStream in = am.open(assetPath);
             OutputStream out = new FileOutputStream(destFile)) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) != -1) {
                out.write(buf, 0, n);
            }
        } catch (IOException e) {
            // 空目录在 assets 里 list 不到子项时可能走到这里：没有可拷贝的文件就跳过
            if (destFile.length() == 0 && !destFile.exists()) {
                return;
            }
            throw e;
        }
    }
}
