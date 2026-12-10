package com.tinyc;

import java.io.File;

/**
 * JNI 声明层：全部 native 方法在此集中声明，实现在 jni/tinyc_jni.c，
 * 编入双形态文件的安卓变体 libtinyc-&lt;target&gt;.so（规格 7.4：JNI 层只进安卓变体）。
 *
 * <p>方法与 libtcc 的 {@code tcc_*} 一一对应；{@code nativeRunCli} 对应
 * 双形态文件的 {@code tinyc_main} 入口。TCCState 以 long 句柄（原生指针）传递。</p>
 *
 * <p>本类不含任何 android.* 依赖，可在 JVM 上独立编译校验。</p>
 */
final class TinycNative {

    private static String loadedTarget = null;

    /**
     * 加载当前设备 ABI 对应目标的 .so（见 {@link TinycAssets#tripleForCurrentAbi()}）。
     * 若进程里已加载了别的目标的 .so，直接保持（一个进程只能有一个目标，
     * 见 {@link #ensureLoaded(String)}），不抛错——Tinyc.create() 走这条路，
     * 调用者不该因为此前已选了交叉目标而建不出会话。
     */
    static synchronized void ensureLoaded() {
        if (loadedTarget != null) {
            return;
        }
        ensureLoaded(TinycAssets.tripleForCurrentAbi());
    }

    /**
     * 加载给定目标的 .so（libtinyc-&lt;target&gt;.so，'-' 换成 '_'）。
     * 一个进程只能加载一个目标：JNI 方法按名解析，先生效者胜——第二个
     * .so 的同名 JNI 方法不会重新绑定，调用仍会走到先加载的那个目标的
     * 编译器里。所以首次加载后换目标抛 IllegalStateException，而不是
     * 静默用错编译器。同一目标重复调用直接返回。
     */
    static synchronized void ensureLoaded(String targetTriple) {
        if (loadedTarget != null) {
            if (loadedTarget.equals(targetTriple)) {
                return;
            }
            throw new IllegalStateException(
                    "Tinyc native library already loaded for " + loadedTarget
                    + ", cannot switch to " + targetTriple
                    + " in the same process");
        }
        System.loadLibrary("tinyc-" + targetTriple.replace('-', '_'));
        loadedTarget = targetTriple;
    }

    /**
     * 从组件缓存里的文件加载给定目标的 .so（轮 212：交叉目标的 .so
     * 不在 AAR 的 jniLibs 里，是按需下载的 compiler 组件，经
     * {@link TinycComponents#ensureCompilerSo} 备齐后以绝对路径
     * System.load）。一个进程只能加载一个目标的约束与
     * {@link #ensureLoaded(String)} 相同。
     */
    static synchronized void ensureLoadedFromFile(File soFile,
                                                  String targetTriple) {
        if (loadedTarget != null) {
            if (loadedTarget.equals(targetTriple)) {
                return;
            }
            throw new IllegalStateException(
                    "Tinyc native library already loaded for " + loadedTarget
                    + ", cannot switch to " + targetTriple
                    + " in the same process");
        }
        System.load(soFile.getAbsolutePath());
        loadedTarget = targetTriple;
    }

    /** 本进程已加载的目标 triple，未加载时为 null（映像子进程交接要按它让 runner 加载同一个目标）。 */
    static String loadedTargetOrNull() {
        return loadedTarget;
    }

    private TinycNative() { }

    // ---- 生命周期 ----
    static native long nativeNew();
    static native void nativeDelete(long state);

    // ---- 配置 ----
    static native void nativeSetLibPath(long state, String path);
    static native void nativeSetErrorListener(long state, Tinyc.ErrorListener listener);
    static native int nativeSetOptions(long state, String options);
    static native int nativeSetOutputType(long state, int outputType);
    static native void nativeSetIO(long state, TinycIO io);

    // ---- 预处理 ----
    static native int nativeAddIncludePath(long state, String pathname);
    static native int nativeAddSysincludePath(long state, String pathname);
    static native void nativeDefineSymbol(long state, String sym, String value);
    static native void nativeUndefineSymbol(long state, String sym);

    // ---- 编译 ----
    static native int nativeAddFile(long state, String filename);
    static native int nativeCompileString(long state, String source);

    // ---- 链接与输出 ----
    static native int nativeAddLibraryPath(long state, String pathname);
    static native int nativeAddLibrary(long state, String libraryName);
    // 返回 0 成功；-2 签名不支持；-3 跳板槽位已满；其余非 0 为 tcc_add_symbol 失败。
    static native int nativeAddSymbol(long state, String name, String signature,
                                      Tinyc.HostFunction fn);
    static native int nativeOutputFile(long state, String filename);
    static native int nativeRelocate(long state);
    static native long nativeGetSymbol(long state, String name);
    static native int nativeRun(long state, String[] argv);
    // 返回打包的终止状态（见 Tinyc.RunStatus.decode），-1 为未能启动。
    static native long nativeRunMode(long state, int mode, String[] argv);

    // ---- 用户态装载器（tinyc_image_*） ----
    static native long nativeImageLoad(String path);
    static native long nativeImageLoadMemory(byte[] data, String name);
    static native long nativeImageRun(long image, int mode, String[] argv);
    static native long nativeImageSymbol(long image, String name);
    static native void nativeImageFree(long image);
    static native String nativeImageLastError();

    // ---- main 入口（命令行语义，argv[0] 已由 Java 层填好） ----
    static native int nativeRunCli(String[] argv);
    static native int nativeRunCliWithIO(String[] argv, TinycIO io);
}
