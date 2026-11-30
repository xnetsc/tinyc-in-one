package com.tinyc;

/**
 * 用户态装载器装入的可执行映像（ELF），对应 libtcc 的
 * {@code tinyc_image_*} 接口。映像由装载器自己映射、重定位、绑定后
 * 运行，不经系统装载器、不从磁盘执行文件——Android 上 targetSdk 29+
 * 的应用无法 exec 落盘的可执行文件，装载器绕开的正是这条限制。
 *
 * <p>只支持位置无关映像（ET_DYN）；映像旁边的依赖由装载器递归装入，
 * 其余依赖取自宿主进程。用完必须 {@link #close()}。
 */
public final class TinycImage implements AutoCloseable {

    private long image;
    private boolean closed;

    private TinycImage(long image) {
        this.image = image;
    }

    /** 从文件装入一个可执行映像。 */
    public static TinycImage load(String path) {
        long img = TinycNative.nativeImageLoad(path);
        if (img == 0) {
            throw new TinycException("cannot load image " + path + ": "
                    + TinycNative.nativeImageLastError());
        }
        return new TinycImage(img);
    }

    /** 从字节数组装入一个可执行映像；name 只作诊断标签。 */
    public static TinycImage loadMemory(byte[] data, String name) {
        long img = TinycNative.nativeImageLoadMemory(data, name);
        if (img == 0) {
            throw new TinycException("cannot load image from memory: "
                    + TinycNative.nativeImageLastError());
        }
        return new TinycImage(img);
    }

    /**
     * 以给定模式运行映像入口，返回终止状态（语义见 {@link RunStatus}
     * 与 {@link Tinyc#runMode}）。args 的第一个元素是映像的 argv[0]。
     */
    public RunStatus run(String mode, String... args) {
        if (closed) {
            throw new IllegalStateException("image already closed");
        }
        long packed = TinycNative.nativeImageRun(
                image, RunStatus.parseMode(mode), args);
        if (packed == -1L) {
            throw new TinycException("image run failed: "
                    + TinycNative.nativeImageLastError());
        }
        return RunStatus.decode(packed);
    }

    /** 映像导出符号的地址；没有该符号返回 0。 */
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
}
