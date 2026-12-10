package com.tinyc.consumertest;

import android.util.Log;

import org.junit.rules.TestRule;
import org.junit.runner.Description;
import org.junit.runners.model.Statement;

import java.util.Map;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.ThreadFactory;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

/**
 * Per-test wall-clock bound for the device test suite. A test that
 * does not finish within the limit fails with the state of the
 * process at that moment (the test thread's stack and every other
 * thread's stack, also written to the log), and the rest of the
 * suite continues: one wedged test must never consume the whole
 * CI job, which is what an unbounded native or binder wait did
 * before this rule existed (round 222: a parallel subprocess run
 * wedged in the runner process and the job burned its full
 * 360-minute timeout with 13 tests never started). The limit is
 * far above the observed device-test durations (seconds to tens
 * of seconds, cross compiles included); it is a guard against the
 * unbounded case, not an expectation. The wedged thread is a
 * daemon so it cannot keep the instrumentation process alive
 * after the suite has finished without it.
 */
public final class BoundedTestTimeout implements TestRule {

    private static final String TAG = "BoundedTestTimeout";
    private static final long LIMIT_MS = 5 * 60 * 1000L;

    @Override
    public Statement apply(final Statement base, final Description description) {
        return new Statement() {
            @Override
            public void evaluate() throws Throwable {
                ExecutorService exec = Executors.newSingleThreadExecutor(
                        new ThreadFactory() {
                            @Override
                            public Thread newThread(Runnable r) {
                                Thread t = new Thread(r,
                                        "bounded-test-"
                                                + description.getMethodName());
                                t.setDaemon(true);
                                return t;
                            }
                        });
                Future<Throwable> done = exec.submit(() -> {
                    try {
                        base.evaluate();
                        return null;
                    } catch (Throwable t) {
                        return t;
                    }
                });
                Throwable failure;
                try {
                    failure = done.get(LIMIT_MS, TimeUnit.MILLISECONDS);
                } catch (TimeoutException e) {
                    String state = dumpState(description);
                    Log.e(TAG, state);
                    exec.shutdownNow();
                    throw new AssertionError(state);
                } catch (ExecutionException e) {
                    failure = e.getCause();
                } finally {
                    exec.shutdown();
                }
                if (failure != null) {
                    throw failure;
                }
            }
        };
    }

    private static String dumpState(Description description) {
        StringBuilder sb = new StringBuilder();
        sb.append("test did not finish within ").append(LIMIT_MS)
                .append(" ms: ").append(description.getDisplayName())
                .append("\nprocess thread state at the timeout:");
        for (Map.Entry<Thread, StackTraceElement[]> e
                : Thread.getAllStackTraces().entrySet()) {
            Thread t = e.getKey();
            sb.append("\nthread \"").append(t.getName())
                    .append("\" ").append(t.getState());
            for (StackTraceElement el : e.getValue()) {
                sb.append("\n    at ").append(el);
            }
        }
        return sb.toString();
    }
}
