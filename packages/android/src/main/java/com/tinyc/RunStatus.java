package com.tinyc;

/**
 * 一次带模式运行的终止状态，对应 libtcc 的 {@code TCCRunStatus}。
 *
 * <p>{@code kind} 为 {@code "exited"} 时程序正常终止，{@code exitCode}
 * 是退出码；为 {@code "signaled"} 时程序被信号杀死，{@code signal} 是
 * 信号号（只有子进程模式能报回信号；进程内模式下崩溃与宿主同归于尽，
 * 不产生状态）。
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

    /** JNI 打包格式解码：高 32 位是 kind，低 32 位是退出码或信号号。 */
    static RunStatus decode(long packed) {
        int kind = (int) (packed >> 32);
        int value = (int) packed;
        if (kind == 1) {
            return new RunStatus("signaled", 0, value);
        }
        return new RunStatus("exited", value, 0);
    }

    /** 模式名解析："in-process" / "subprocess"，其余指名报错。 */
    static int parseMode(String mode) {
        if (mode == null || mode.equals("in-process") || mode.equals("in_process")) {
            return IN_PROCESS;
        }
        if (mode.equals("subprocess") || mode.equals("child")) {
            return SUBPROCESS;
        }
        throw new TinycException("unknown run mode: " + mode
                + " (use 'in-process' or 'subprocess')");
    }

    @Override
    public String toString() {
        if (kind.equals("signaled")) {
            return "RunStatus(signaled, signal=" + signal + ")";
        }
        return "RunStatus(exited, exitCode=" + exitCode + ")";
    }
}
