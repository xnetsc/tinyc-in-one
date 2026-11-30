package tinyc;

import java.lang.foreign.Arena;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;

/**
 * 用户态装载器装入的可执行映像（ELF 宿主上是 ELF，Windows 上是 PE），
 * 对应 libtcc 的 {@code tinyc_image_*} 接口。映像由装载器自己映射、
 * 重定位、绑定后运行，不经系统装载器、不从磁盘执行文件。
 *
 * <p>只支持位置无关映像；映像旁边的依赖由装载器递归装入，其余依赖
 * 取自宿主进程。用完必须 {@link #close()}。
 */
public final class TccImage implements AutoCloseable {

    private MemorySegment image;
    private boolean closed;

    private TccImage(MemorySegment image) {
        this.image = image;
    }

    private static void requireLoader() {
        if (Native.IMG_LOAD_FILE == null) {
            throw new TccException(
                    "the tinyc_image loader is not available in this native build");
        }
    }

    static String lastError() {
        if (Native.IMG_LAST_ERROR == null) {
            return "loader not available";
        }
        try {
            MemorySegment seg = (MemorySegment) Native.IMG_LAST_ERROR.invokeExact();
            if (seg == null || seg.address() == 0) {
                return "unknown error";
            }
            return seg.reinterpret(1 << 12).getString(0, StandardCharsets.UTF_8);
        } catch (Throwable t) {
            throw new TccException("tinyc_image_last_error failed", t);
        }
    }

    /** 从文件装入一个可执行映像。 */
    public static TccImage load(Path path) {
        requireLoader();
        try (Arena a = Arena.ofConfined()) {
            MemorySegment img;
            try {
                img = (MemorySegment) Native.IMG_LOAD_FILE.invokeExact(
                        Native.cstr(a, path.toString()));
            } catch (Throwable t) {
                throw new TccException("tinyc_image_load_file failed", t);
            }
            if (img == null || img.address() == 0) {
                throw new TccException("cannot load image " + path + ": " + lastError());
            }
            return new TccImage(img);
        }
    }

    /** 从字节数组装入一个可执行映像；name 只作诊断标签。 */
    public static TccImage loadMemory(byte[] data, String name) {
        requireLoader();
        try (Arena a = Arena.ofConfined()) {
            MemorySegment buf = a.allocate(data.length == 0 ? 1 : data.length);
            if (data.length > 0) {
                buf.copyFrom(MemorySegment.ofArray(data));
            }
            MemorySegment img;
            MemorySegment nameSeg = name == null
                    ? MemorySegment.NULL : Native.cstr(a, name);
            try {
                img = (MemorySegment) Native.IMG_LOAD_MEMORY.invokeExact(
                        buf, (long) data.length, nameSeg);
            } catch (Throwable t) {
                throw new TccException("tinyc_image_load_memory failed", t);
            }
            if (img == null || img.address() == 0) {
                throw new TccException("cannot load image from memory: " + lastError());
            }
            return new TccImage(img);
        }
    }

    /**
     * 以给定模式运行映像入口，返回终止状态（语义见 {@link RunStatus}
     * 与 {@link TccSession#runMode}）。{@code args[0]} 是映像的 argv[0]。
     */
    public RunStatus run(String mode, String... args) {
        if (closed) {
            throw new IllegalStateException("image already closed");
        }
        int rc;
        MemorySegment statusSeg;
        try (Arena a = Arena.ofConfined()) {
            MemorySegment argv = a.allocate(ValueLayout.ADDRESS, (long) args.length + 1);
            for (int i = 0; i < args.length; i++) {
                argv.setAtIndex(ValueLayout.ADDRESS, i, Native.cstr(a, args[i]));
            }
            statusSeg = a.allocate(12);
            try {
                rc = (int) Native.IMG_RUN.invokeExact(
                        image, RunStatus.parseMode(mode), args.length, argv, statusSeg);
            } catch (Throwable t) {
                throw new TccException("tinyc_image_run failed", t);
            }
            if (rc != 0) {
                throw new TccException("image run failed: " + lastError());
            }
            return RunStatus.fromNative(statusSeg);
        }
    }

    /** 映像导出符号的地址；没有该符号返回 null。 */
    public MemorySegment symbol(String name) {
        if (closed) {
            throw new IllegalStateException("image already closed");
        }
        try (Arena a = Arena.ofConfined()) {
            MemorySegment seg;
            try {
                seg = (MemorySegment) Native.IMG_SYMBOL.invokeExact(
                        image, Native.cstr(a, name));
            } catch (Throwable t) {
                throw new TccException("tinyc_image_symbol failed", t);
            }
            return seg == null || seg.address() == 0 ? null : seg;
        }
    }

    @Override
    public void close() {
        if (closed) {
            return;
        }
        closed = true;
        if (image != null && image.address() != 0) {
            try {
                Native.IMG_FREE.invokeExact(image);
            } catch (Throwable t) {
                throw new TccException("tinyc_image_free failed", t);
            }
            image = null;
        }
    }
}
