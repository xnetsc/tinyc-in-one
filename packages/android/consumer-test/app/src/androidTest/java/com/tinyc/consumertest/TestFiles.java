package com.tinyc.consumertest;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * java.io 文件助手，供本包的设备侧测试共用。java.nio.file.Files
 * 是安卓 API 26 才有的包、InputStream.readAllBytes 是 API 34
 * 才有的方法，本测试 app 的 minSdk 是 24，低版本设备上跑测试
 * 时这些调用都不存在，故一律走手写循环（与 AAR 本体的
 * TinycComponents / TinycAssets 同口径）。
 */
final class TestFiles {

    private TestFiles() { }

    static byte[] readAllBytes(File f) throws IOException {
        try (InputStream in = new FileInputStream(f)) {
            ByteArrayOutputStream bos = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) != -1) {
                bos.write(buf, 0, n);
            }
            return bos.toByteArray();
        }
    }

    static void writeAllBytes(File f, byte[] data) throws IOException {
        try (OutputStream out = new FileOutputStream(f)) {
            out.write(data);
        }
    }
}
