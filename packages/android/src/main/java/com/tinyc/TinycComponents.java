package com.tinyc;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.net.URLConnection;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.zip.GZIPInputStream;

/**
 * 轮 212 组件获取（安卓侧）：AAR 只随包两个安卓自目标的 toolchain /
 * sysroot 与自目标 .so；其余目标的 compiler 组件（单个
 * {@code libtinyc-<target>.so}）与 sysroot 组件（统一布局的
 * {@code sysroot/<target>} 整树）在首次用到时从组件基址下载、按
 * AAR 内 {@code packaging-manifest.json} 的 components 节校验
 * sha256、解压进组件缓存，再把统一 sysroot 映射成设备侧编译器
 * 惯用的 toolchain / sysroot 两棵树（与 build.sh 旧 assets 暂存
 * 逐项同形：crt 对象进 toolchain/lib、win32 整树、darwin 的 .tbd
 * 与默认库、none 的平台库与 flatstart）。
 *
 * <p>基址顺序：系统属性 {@code tinyc.component.base.url}（测试/部署
 * 注入）&gt; 环境变量 {@code TINYC_COMPONENT_BASE_URL} &gt; 清单
 * baseUrl。前两者是部署配置，不是用户步骤。获取失败抛
 * {@link IOException}：点名组件、试过的 URL 与原因，并附手动步骤
 * （把归档放到缓存的 downloads/ 里重试即自动校验使用）。</p>
 *
 * <p>本类不依赖 android.*，可在 JVM 上独立编译与测试
 * （见 TinycJvmTest）。缓存根由调用方给（设备上是
 * filesDir/tinyc-components），其下按发行版本分目录，内含
 * downloads/、.components/ 与解压出的统一布局。</p>
 */
public final class TinycComponents {

    private TinycComponents() { }

    // ------------------------------------------------------------ 清单

    /** components 节里的一个组件条目。 */
    public static final class Item {
        public final String name;
        public final String kind;
        public final String host;   // sysroot 条目为 null
        public final String target;
        public final String file;
        public final String sha256;

        Item(String name, String kind, String host, String target,
             String file, String sha256) {
            this.name = name;
            this.kind = kind;
            this.host = host;
            this.target = target;
            this.file = file;
            this.sha256 = sha256;
        }
    }

    /** 解析后的 components 节。 */
    public static final class Manifest {
        public final String version;
        public final String baseUrl;
        public final Map<String, Item> items = new LinkedHashMap<>();

        Manifest(String version, String baseUrl) {
            this.version = version;
            this.baseUrl = baseUrl;
        }

        public Item item(String name) {
            return items.get(name);
        }
    }

    /** 解析 packaging-manifest.json 的 components 节。清单由
     * packaging/components.py 生成，字段是平坦字符串，本解析按
     * 括号深度截取对象（字符串字面量内的括号不计数）。 */
    public static Manifest parseManifest(String json) throws IOException {
        String comp = rawValue(json, "components");
        if (comp == null) {
            throw new IOException("tinyc: the packaging manifest has no "
                    + "components section; the package is incomplete");
        }
        Manifest mf = new Manifest(field(comp, "version"),
                                   field(comp, "baseUrl"));
        String itemsRaw = rawValue(comp, "items");
        if (itemsRaw != null) {
            int i = 0;
            while (true) {
                int s = itemsRaw.indexOf('{', i);
                if (s < 0) {
                    break;
                }
                int e = valueEnd(itemsRaw, s);
                String obj = itemsRaw.substring(s, e);
                Item it = new Item(field(obj, "name"), field(obj, "kind"),
                        fieldOrNull(obj, "host"), field(obj, "target"),
                        field(obj, "file"), field(obj, "sha256"));
                mf.items.put(it.name, it);
                i = e;
            }
        }
        return mf;
    }

    /** 组件基址：部署配置优先于清单里打包时注入的地址。 */
    public static String baseUrl(Manifest mf) {
        String prop = System.getProperty("tinyc.component.base.url");
        if (prop != null && !prop.trim().isEmpty()) {
            return prop;
        }
        String env = System.getenv("TINYC_COMPONENT_BASE_URL");
        if (env != null && !env.trim().isEmpty()) {
            return env;
        }
        return mf.baseUrl;
    }

    // ------------------------------------------------------------ 获取

    /** 版本化的缓存根：cacheBase/&lt;发行版本&gt;。 */
    public static File cacheRoot(Manifest mf, File cacheBase) {
        return new File(cacheBase, mf.version);
    }

    /**
     * 备齐一个组件并返回其载荷路径：compiler 组件返回解压出的
     * {@code libtinyc-<target>.so}，sysroot 组件返回解压出的
     * {@code sysroot/<target>} 目录。标记（.components/&lt;name&gt;.json，
     * 最后写）里的 sha256 与清单一致且载荷在位时直接复用。
     */
    public static File ensureComponent(Manifest mf, File cacheBase,
                                       String name, File payload)
            throws IOException {
        Item item = mf.item(name);
        if (item == null) {
            throw new IOException("tinyc: the packaging manifest's "
                    + "components section has no entry " + name
                    + "; the package is incomplete");
        }
        File root = cacheRoot(mf, cacheBase);
        File marker = new File(new File(root, ".components"),
                               name + ".json");
        if (marker.isFile() && payload.exists()) {
            String recorded = fieldOrNull(
                    new String(readAllBytes(marker),
                            StandardCharsets.UTF_8), "sha256");
            if (item.sha256.equals(recorded)) {
                return payload;
            }
        }
        fetch(mf, item, root);
        if (!payload.exists()) {
            throw new IOException("tinyc: component " + name
                    + " fetched but its payload is missing: " + payload);
        }
        return payload;
    }

    // ------------------------------------------------------------ 服务镜像提供者
    /* 轮 213：服务镜像是独立组件 svcimg-<arch>-none，只在平坦程序真
     * 引用服务面时才取。交叉初始化（TinycAssets.initCross）把清单与
     * 缓存基目录注册到这里；编译器在库路径里找不到镜像时经 JNI 回调
     * provideServiceImage：按镜像名推出架构、备齐该架构的 svcimg
     * 组件、返回缓存里镜像的绝对路径，编译器自拷到产物旁。获取失败
     * 不能以异常穿 JNI/C 边界：错误存进 sSvcFetchError，链接按原有
     * 点名报错失败，随后由 Tinyc 的 outputFile / runCli 在编译失败
     * 后取出浮现，形状与其它组件获取失败一致。 */

    private static Manifest sRuntimeManifest;
    private static File sRuntimeCacheBase;
    private static volatile String sSvcFetchError;

    /** 注册组件运行时状态（清单 + 缓存基目录），供服务镜像提供者用。 */
    public static synchronized void initComponentRuntime(Manifest mf,
                                                         File cacheBase) {
        sRuntimeManifest = mf;
        sRuntimeCacheBase = cacheBase;
    }

    /** 取出并清空存下的服务镜像获取错误，没有时返回 null。 */
    public static String takeSvcFetchError() {
        String e = sSvcFetchError;
        sSvcFetchError = null;
        return e;
    }

    /** 清空存下的服务镜像获取错误（一次新的编译开始时调用）。 */
    public static void clearSvcFetchError() {
        sSvcFetchError = null;
    }

    /**
     * 服务镜像提供者：由 tinyc_jni.c 的 tcc_set_svc_image_provider
     * 跳板以文件名调用，名字是部署单元一对中的任一（peer 服务
     * 镜像 {@code service-x86_64-peer-none.img} 或其分区计划
     * {@code peerplan-x86_64.bin}）。返回缓存内该文件的绝对路径；
     * 不提供（名字不对、运行时未注册、获取失败）时返回 null，
     * 获取失败的详情经 {@link #takeSvcFetchError()} 浮现。
     * 本方法吞掉一切异常。
     */
    public static String provideServiceImage(String imgname) {
        try {
            Manifest mf;
            File cacheBase;
            synchronized (TinycComponents.class) {
                mf = sRuntimeManifest;
                cacheBase = sRuntimeCacheBase;
            }
            if (mf == null || cacheBase == null) {
                return null;
            }
            // 两个名字都按架构推出平坦目标 <arch>-none。
            String target = null;
            if (imgname.startsWith("service-")
                    && imgname.endsWith("-peer-none.img")) {
                target = imgname.substring("service-".length(),
                        imgname.length() - "-peer-none.img".length())
                        + "-none";
            } else if (imgname.startsWith("peerplan-")
                    && imgname.endsWith(".bin")) {
                target = imgname.substring("peerplan-".length(),
                        imgname.length() - ".bin".length()) + "-none";
            }
            if (target == null) {
                return null;
            }
            File root = cacheRoot(mf, cacheBase);
            File img = new File(root, "sysroot/" + target
                    + "/lib/tcc/" + imgname);
            ensureComponent(mf, cacheBase, "svcimg-" + target, img);
            return img.isFile() ? img.getAbsolutePath() : null;
        } catch (Throwable t) {
            sSvcFetchError = t.getMessage() != null ? t.getMessage()
                    : "tinyc: service image fetch failed: " + t;
            return null;
        }
    }

    /** 备齐某交叉目标在给定安卓宿主上的 compiler 组件，返回 .so 文件。 */
    public static File ensureCompilerSo(Manifest mf, File cacheBase,
                                        String host, String target)
            throws IOException {
        File root = cacheRoot(mf, cacheBase);
        File so = new File(root, TinycAssets.soNameForTriple(target));
        return ensureComponent(mf, cacheBase,
                "comp-" + host + "-" + target, so);
    }

    private static void fetch(Manifest mf, Item item, File root)
            throws IOException {
        String url = baseUrl(mf).replaceAll("/+$", "") + "/" + item.file;
        File downloads = new File(root, "downloads");
        if (!downloads.isDirectory() && !downloads.mkdirs()) {
            throw new IOException("cannot create " + downloads);
        }
        File archive = new File(downloads, item.file);
        try {
            if (!archive.isFile()) {
                File tmp = new File(downloads,
                        item.file + ".tmp-" + System.nanoTime());
                try {
                    download(url, tmp);
                    if (!tmp.renameTo(archive)) {
                        copyBytes(tmp, archive);
                        tmp.delete();
                    }
                } catch (IOException | RuntimeException e) {
                    tmp.delete();
                    throw new IOException("download of component "
                            + item.name + " failed: " + e.getMessage(), e);
                }
            }
            String digest = sha256File(archive);
            if (!digest.equals(item.sha256)) {
                throw new IOException("component " + item.name
                        + ": sha256 mismatch for " + archive + ": expected "
                        + item.sha256 + ", got " + digest
                        + "; the file is not used");
            }
            extractTarGz(archive, root);
        } catch (IOException e) {
            throw new IOException(e.getMessage()
                    + "\nTo install it manually: download " + url
                    + " and place the file at " + archive + ", then retry - "
                    + "the archive is verified against the sha256 recorded "
                    + "in the packaging manifest before it is used. "
                    + "A different download mirror can be configured with "
                    + "the TINYC_COMPONENT_BASE_URL deployment setting.", e);
        }
        File markerDir = new File(root, ".components");
        if (!markerDir.isDirectory() && !markerDir.mkdirs()) {
            throw new IOException("cannot create " + markerDir);
        }
        writeAllBytes(new File(markerDir, item.name + ".json"),
                ("{\"name\": \"" + item.name + "\", \"file\": \""
                        + item.file + "\", \"sha256\": \"" + item.sha256
                        + "\"}\n").getBytes(StandardCharsets.UTF_8));
    }

    private static void download(String url, File dest) throws IOException {
        URLConnection conn = new URL(url).openConnection();
        conn.setConnectTimeout(30000);
        conn.setReadTimeout(120000);
        conn.setRequestProperty("User-Agent", "tinyc-component-fetch");
        if (conn instanceof HttpURLConnection) {
            HttpURLConnection http = (HttpURLConnection) conn;
            http.setInstanceFollowRedirects(true);
            int status = http.getResponseCode();
            if (status != HttpURLConnection.HTTP_OK) {
                throw new IOException("HTTP " + status + " for " + url);
            }
        }
        try (InputStream in = conn.getInputStream();
             OutputStream out = new FileOutputStream(dest)) {
            byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) >= 0) {
                out.write(buf, 0, n);
            }
        } catch (IOException e) {
            throw new IOException("cannot fetch " + url + ": "
                    + e.getMessage(), e);
        }
    }

    private static String sha256File(File f) throws IOException {
        MessageDigest md;
        try {
            md = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new IOException("SHA-256 unavailable", e);
        }
        try (InputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) >= 0) {
                md.update(buf, 0, n);
            }
        }
        StringBuilder sb = new StringBuilder();
        for (byte b : md.digest()) {
            sb.append(String.format("%02x", b));
        }
        return sb.toString();
    }

    /* 手写 tar 读取（ustar + GNU longname 'L' + pax 'x' 的 path 记录），
     * 与 packaging/components.py 产出的归档形状对齐。绝对路径与 ..
     * 条目拒绝：归档永远不写出缓存根之外。 */
    private static void extractTarGz(File archive, File root)
            throws IOException {
        byte[] tar;
        try (InputStream in = new GZIPInputStream(
                new ByteArrayInputStream(readAllBytes(archive)))) {
            java.io.ByteArrayOutputStream bos =
                    new java.io.ByteArrayOutputStream();
            byte[] chunk = new byte[1 << 16];
            int n;
            while ((n = in.read(chunk)) >= 0) {
                bos.write(chunk, 0, n);
            }
            tar = bos.toByteArray();
        }
        int off = 0;
        String longName = null;
        String paxPath = null;
        while (off + 512 <= tar.length) {
            boolean zero = true;
            for (int i = off; i < off + 512; i++) {
                if (tar[i] != 0) {
                    zero = false;
                    break;
                }
            }
            if (zero) {
                break;
            }
            String name = tarText(tar, off, 100);
            int mode = tarOctal(tar, off + 100, 8);
            int size = tarOctal(tar, off + 124, 12);
            char type = (char) tar[off + 156];
            String prefix = tarText(tar, off + 345, 155);
            if (!prefix.isEmpty()) {
                name = prefix + "/" + name;
            }
            int dataStart = off + 512;
            if (type == 'L') {
                longName = new String(tar, dataStart, size,
                        StandardCharsets.UTF_8).replaceAll("\0.*$", "");
            } else if (type == 'x') {
                String rec = new String(tar, dataStart, size,
                        StandardCharsets.UTF_8);
                java.util.regex.Matcher m = java.util.regex.Pattern
                        .compile("(?:^|\n)\\d+ path=(.*)\n").matcher(rec);
                paxPath = m.find() ? m.group(1) : null;
            } else if (type == '0' || type == '\0') {
                String finalName = paxPath != null ? paxPath
                        : longName != null ? longName : name;
                if (finalName.startsWith("/")
                        || Arrays.asList(finalName.split("/"))
                                .contains("..")) {
                    throw new IOException("unsafe path in component "
                            + "archive: " + finalName);
                }
                File dest = new File(root, finalName);
                if (dest.getParentFile() != null) {
                    dest.getParentFile().mkdirs();
                }
                writeAllBytes(dest, Arrays.copyOfRange(
                        tar, dataStart, dataStart + size));
                if ((mode & 0100) != 0) {
                    dest.setExecutable(true);
                }
                longName = null;
                paxPath = null;
            } else {
                longName = null;
                paxPath = null;
            }
            off = dataStart + ((size + 511) / 512) * 512;
        }
    }

    private static String tarText(byte[] tar, int off, int len) {
        int end = off;
        while (end < off + len && tar[end] != 0) {
            end++;
        }
        return new String(tar, off, end - off, StandardCharsets.UTF_8);
    }

    private static int tarOctal(byte[] tar, int off, int len) {
        String s = tarText(tar, off, len).trim();
        return s.isEmpty() ? 0 : Integer.parseInt(s, 8);
    }

    // ------------------------------------------------------------ 映射

    /**
     * 备齐目标的 sysroot 组件，并把统一 sysroot 映射成设备侧的两棵
     * 树，写进 workRoot 下的 toolchain/ 与 sysroot/（与 build.sh 旧
     * assets 暂存逐项同形，见类注释）。已映射且标记完整时直接复用。
     * 返回 {toolchainDir, sysrootDir}。
     */
    public static File[] mapTarget(Manifest mf, File cacheBase,
                                   String target, File workRoot)
            throws IOException {
        File toolchainDir = new File(workRoot, "toolchain");
        File sysrootDir = new File(workRoot, "sysroot");
        File marker = new File(workRoot, ".components-mapped");
        if (marker.isFile() && toolchainDir.isDirectory()
                && sysrootDir.isDirectory()) {
            return new File[]{toolchainDir, sysrootDir};
        }
        File root = cacheRoot(mf, cacheBase);
        File s = new File(new File(root, "sysroot"), target);
        ensureComponent(mf, cacheBase, "sysroot-" + target, s);
        File tcc = new File(new File(s, "lib"), "tcc");

        // ---- toolchain/include：内建头（mingw 在 win32 树里） ----
        File tcInc = new File(toolchainDir, "include");
        if (target.equals("x86_64-w64-mingw32")) {
            copyTree(new File(new File(tcc, "win32"), "include"), tcInc);
        } else {
            copyTree(new File(tcc, "include"), tcInc);
        }
        // ---- toolchain/lib ----
        File tcLib = new File(toolchainDir, "lib");
        if (!tcLib.isDirectory() && !tcLib.mkdirs()) {
            throw new IOException("cannot create " + tcLib);
        }
        if (!target.equals("wasm32-wasi")) {
            // libtcc1.a 的位置随家族不同：PE 家族在 win32 树里
            // （lib/tcc/win32/lib/libtcc1.a，与单源 dist 及组件
            // 归档的布局一致，212 前的 assets 暂存也是经 dist
            // 清单的 libtcc1 条目从那里取的），其余家族在
            // lib/tcc/ 顶层。win32 若按顶层取，组件里根本没有
            // 那个文件，映射第一步就报缺失（轮 222 实测）。
            File tcc1 = target.equals("x86_64-w64-mingw32")
                    ? new File(new File(new File(tcc, "win32"), "lib"),
                               "libtcc1.a")
                    : new File(tcc, "libtcc1.a");
            copyFile(tcc1, new File(tcLib, "libtcc1.a"));
        }
        if (target.endsWith("-linux-gnu")) {
            for (String f : new String[]{"crt1.o", "crti.o", "crtn.o"}) {
                copyFile(new File(new File(tcc, "libc"), f),
                         new File(tcLib, f));
            }
        } else if (target.endsWith("-linux-android")) {
            for (String f : new String[]{"crtbegin_dynamic.o",
                    "crtbegin_so.o", "crtend_android.o", "crtend_so.o"}) {
                copyFile(new File(new File(tcc, "libc"), f),
                         new File(tcLib, f));
            }
            copyFile(new File(tcc, "runmain.o"),
                     new File(tcLib, "runmain.o"));
        } else if (target.endsWith("-apple-darwin")) {
            File darwinLib = new File(tcc, "lib");
            String[] names = darwinLib.list();
            if (names != null) {
                for (String n : names) {
                    File src = new File(darwinLib, n);
                    if (src.isFile()) {
                        copyFile(src, new File(tcLib, n));
                    }
                }
            }
        } else if (target.equals("x86_64-w64-mingw32")) {
            copyTree(new File(tcc, "win32"),
                     new File(toolchainDir, "win32"));
        } else if (target.endsWith("-none")) {
            copyFile(new File(tcc, "libtinycplat.a"),
                     new File(tcLib, "libtinycplat.a"));
            copyFile(new File(tcc, "flatstart.o"),
                     new File(tcLib, "flatstart.o"));
        }
        // ---- sysroot/include：家族头树 + 嵌入头 ----
        File srInc = new File(sysrootDir, "include");
        if (target.equals("x86_64-w64-mingw32")) {
            copyTree(new File(new File(tcc, "win32"), "include"), srInc);
        } else if (target.equals("wasm32-wasi")) {
            copyTree(new File(tcc, "include"), srInc);
        } else {
            copyTree(new File(tcc, "include-libc"), srInc);
        }
        copyFile(new File(new File(s, "include"), "libtcc.h"),
                 new File(srInc, "libtcc.h"));
        copyFile(new File(new File(s, "include"), "tinyc_io.h"),
                 new File(srInc, "tinyc_io.h"));
        // ---- sysroot/lib：只有 ELF 家族与 win32 有 ----
        if (target.endsWith("-linux-gnu")
                || target.endsWith("-linux-android")) {
            copyTree(new File(tcc, "libc"), new File(sysrootDir, "lib"));
        } else if (target.equals("x86_64-w64-mingw32")) {
            copyTree(new File(new File(tcc, "win32"), "lib"),
                     new File(sysrootDir, "lib"));
        }
        // 标记最后写：中途被杀重启时会重新映射，不把半成品当完整数据用
        writeAllBytes(marker,
                (target + "\n").getBytes(StandardCharsets.UTF_8));
        return new File[]{toolchainDir, sysrootDir};
    }

    private static void copyTree(File src, File dst) throws IOException {
        if (!src.isDirectory()) {
            throw new IOException("component sysroot is missing " + src);
        }
        if (!dst.isDirectory() && !dst.mkdirs()) {
            throw new IOException("cannot create " + dst);
        }
        String[] names = src.list();
        if (names == null) {
            return;
        }
        for (String n : names) {
            File s = new File(src, n);
            File d = new File(dst, n);
            if (s.isDirectory()) {
                copyTree(s, d);
            } else {
                copyFile(s, d);
            }
        }
    }

    private static void copyFile(File src, File dst) throws IOException {
        if (!src.isFile()) {
            throw new IOException("component sysroot is missing " + src);
        }
        if (dst.getParentFile() != null) {
            dst.getParentFile().mkdirs();
        }
        copyBytes(src, dst);
    }

    /* java.io 字节助手。java.nio.file.Files 是安卓 API 26 才有的包，
     * minSdk 24 的设备上整类不存在，故本类一律走 java.io：读尽、
     * 整体写（已存在则截断覆写）、流式拷贝（同为截断覆写），与
     * Files 对应方法的语义一致。 */

    private static byte[] readAllBytes(File f) throws IOException {
        try (InputStream in = new FileInputStream(f)) {
            java.io.ByteArrayOutputStream bos =
                    new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) >= 0) {
                bos.write(buf, 0, n);
            }
            return bos.toByteArray();
        }
    }

    private static void writeAllBytes(File f, byte[] data)
            throws IOException {
        try (OutputStream out = new FileOutputStream(f)) {
            out.write(data);
        }
    }

    private static void copyBytes(File src, File dst) throws IOException {
        try (InputStream in = new FileInputStream(src);
             OutputStream out = new FileOutputStream(dst)) {
            byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) >= 0) {
                out.write(buf, 0, n);
            }
        }
    }

    // ------------------------------------------------------------ JSON 小工具

    /** text[start] 处 JSON 值的结束下标（不含）：按嵌套深度扫描，
     * 字符串字面量内的括号不计数。 */
    private static int valueEnd(String text, int start) throws IOException {
        int depth = 0;
        boolean inString = false;
        for (int i = start; i < text.length(); i++) {
            char ch = text.charAt(i);
            if (inString) {
                if (ch == '\\') {
                    i++;
                } else if (ch == '"') {
                    inString = false;
                }
            } else if (ch == '"') {
                inString = true;
            } else if (ch == '{' || ch == '[') {
                depth++;
            } else if (ch == '}' || ch == ']') {
                if (--depth == 0) {
                    return i + 1;
                }
            }
        }
        throw new IOException("packaging-manifest.json: unterminated JSON value");
    }

    /** 字段的原始 JSON 值片段，找不到返回 null。 */
    private static String rawValue(String obj, String key)
            throws IOException {
        String needle = "\"" + key + "\"";
        int at = obj.indexOf(needle);
        if (at < 0) {
            return null;
        }
        int colon = obj.indexOf(':', at + needle.length());
        if (colon < 0) {
            return null;
        }
        int i = colon + 1;
        while (i < obj.length() && Character.isWhitespace(obj.charAt(i))) {
            i++;
        }
        if (i >= obj.length()) {
            return null;
        }
        char first = obj.charAt(i);
        if (first == '"') {
            int end = obj.indexOf('"', i + 1);
            return end < 0 ? null : obj.substring(i, end + 1);
        }
        if (first == '{' || first == '[') {
            return obj.substring(i, valueEnd(obj, i));
        }
        int end = i;
        while (end < obj.length() && ",}]".indexOf(obj.charAt(end)) < 0) {
            end++;
        }
        return obj.substring(i, end).trim();
    }

    private static String fieldOrNull(String obj, String key)
            throws IOException {
        String raw = rawValue(obj, key);
        if (raw == null || raw.length() < 2 || raw.charAt(0) != '"') {
            return null;
        }
        return raw.substring(1, raw.length() - 1);
    }

    private static String field(String obj, String key) throws IOException {
        String v = fieldOrNull(obj, key);
        if (v == null) {
            throw new IOException("packaging-manifest.json: missing "
                    + "string field " + key);
        }
        return v;
    }
}
