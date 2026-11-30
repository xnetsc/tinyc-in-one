package tinyc;

import java.lang.foreign.MemorySegment;
import java.lang.foreign.ValueLayout;

/**
 * 一次带模式运行的终止状态，对应 libtcc 的 {@code TCCRunStatus}。
 *
 * <p>{@code kind} 为 {@code "exited"} 时程序正常终止，{@code exitCode}
 * 是退出码；为 {@code "signaled"} 时程序被信号杀死，{@code signal} 是
 * 信号号（只有子进程模式在 POSIX 上能报回信号；进程内模式下崩溃与
 * 宿主同归于尽，不产生状态）。
 */
public final class RunStatus {

    /** 模式参数：进程内直接执行。 */
    public static final int IN_PROCESS = 0;
    /** 模式参数：子进程执行。 */
    public static final int SUBPROCESS = 1;

    public final String kind;
    public final int exitCode;
    public final int signal;

    private RunStatus(String kind, int exitCode, int signal) {
        this.kind = kind;
        this.exitCode = exitCode;
        this.signal = signal;
    }

    /** 从原生 TCCRunStatus 结构体（三个 int）解码。 */
    static RunStatus fromNative(MemorySegment status) {
        int kind = status.get(ValueLayout.JAVA_INT, 0);
        int exitCode = status.get(ValueLayout.JAVA_INT, 4);
        int termSignal = status.get(ValueLayout.JAVA_INT, 8);
        if (kind == 1) {
            return new RunStatus("signaled", 0, termSignal);
        }
        return new RunStatus("exited", exitCode, 0);
    }

    /** 模式名解析："in-process" / "subprocess"，其余指名报错。 */
    static int parseMode(String mode) {
        if (mode == null || mode.equals("in-process") || mode.equals("in_process")) {
            return IN_PROCESS;
        }
        if (mode.equals("subprocess") || mode.equals("child")) {
            return SUBPROCESS;
        }
        throw new TccException("unknown run mode: " + mode
                + " (use 'in-process' or 'subprocess')");
    }

    @Override
    public String toString() {
        if (kind.equals("signaled")) {
            return "RunStatus(signaled, signal=" + signal + ")";
        }
        return "RunStatus(exited, exitCode=" + exitCode + ")";
    }

    @Override
    public boolean equals(Object o) {
        if (!(o instanceof RunStatus other)) {
            return false;
        }
        return kind.equals(other.kind) && exitCode == other.exitCode
                && signal == other.signal;
    }

    @Override
    public int hashCode() {
        return java.util.Objects.hash(kind, exitCode, signal);
    }
}
