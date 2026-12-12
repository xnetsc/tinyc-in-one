package tinyc;

import java.io.IOException;
import java.io.InputStream;
import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.SymbolLookup;
import java.lang.foreign.ValueLayout;
import java.lang.invoke.MethodHandle;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Properties;

import static java.lang.foreign.ValueLayout.ADDRESS;
import static java.lang.foreign.ValueLayout.JAVA_INT;
import static java.lang.foreign.ValueLayout.JAVA_LONG;

/**
 * 原生文件定位与全部 downcall 句柄。只在这里加载原生文件，其他类不直接碰。
 *
 * <p>分发模型：包类型 x 宿主 x 目标。宿主（TCC 在哪运行：OS x 64 位 CPU）
 * 决定加载哪个双形态二进制；目标（一二进制一目标，靠并列变体）决定用哪个
 * 变体与哪份 sysroot。Jar 内只有清单与属性文件，原生内容在组件里，
 * 解压后的组件缓存是统一布局：
 *
 * <pre>
 *   packaging-manifest.json          （jar 内：全部组合 + components 节）
 *   natives/&lt;host-triple&gt;/toolchain/&lt;target-triple&gt;/tinyc[.exe]  （缓存内）
 *   sysroot/&lt;target-triple&gt;/lib/tcc/...   （缓存内，每个目标一份，各宿主共享）
 * </pre>
 *
 * <p>定位顺序：
 * <ol>
 *   <li>系统属性 {@code tinyc.native.path} 直接指定本地原生文件（开发/测试用）；
 *       配套的 TCC 运行时目录取系统属性 {@code tinyc.lib.path}，
 *       未给时若原生文件同目录下有 {@code libtcc1.a} 就用该目录。</li>
 *   <li>否则探测宿主 triple（环境变量 {@code TINYC_HOST_TRIPLE} 可覆盖探测，
 *       目标 triple 用 {@code TINYC_TARGET_TRIPLE}，缺省等于宿主），在
 *       {@code packaging-manifest.json} 里查 (host, target) 组合。轮 212 起
 *       jar 不带原生文件：组合的 compiler 组件与目标 sysroot 组件首次
 *       用到时从清单 components 节的 baseUrl 下载（环境变量
 *       {@code TINYC_COMPONENT_BASE_URL} 可覆盖，是部署配置），按清单
 *       sha256 校验后解压进共享组件缓存（{@code TINYC_COMPONENT_CACHE}
 *       或 OS 缓存基目录下 {@code tinyc/<发行版本>}，内为统一布局），
 *       标记与载荷完整时复用。查不到组合时报错并列出包内可用组合；
 *       32 位宿主直接报不支持，不做任何回退。</li>
 * </ol>
 *
 * <p>调用的 C 符号出自 libtcc.h 与 tinyc_io.h 并经导出表核对；libtcc.h 没有
 * {@code tcc_compile_file}，编译文件由 {@code tcc_add_file} 承担，见 {@link TccSession#compileFile}。
 */
final class Native {

    static final Path FILE;
    static final Path RUNTIME_DIR; // 可为 null：无从得知时不自动设置 lib 路径
    static final String HOST_TRIPLE;
    static final String TARGET_TRIPLE;
    /** 已解析组合的 outputs 字段（manifest 原始 JSON 片段）：目标能生成的
     * 输出格式以 dist manifest 为唯一权威，各包清单逐字复制，加载器只读
     * 不写死。开发模式（tinyc.native.path）或清单缺该字段时为 null。 */
    static final String OUTPUTS_JSON;

    static final MethodHandle TCC_NEW;
    static final MethodHandle TCC_DELETE;
    static final MethodHandle TCC_SET_LIB_PATH;
    static final MethodHandle TCC_SET_ERROR_FUNC;
    static final MethodHandle TCC_SET_SVC_IMAGE_PROVIDER;
    static final MethodHandle TCC_SET_IO;
    static final MethodHandle TCC_SET_OPTIONS;
    static final MethodHandle TCC_ADD_INCLUDE_PATH;
    static final MethodHandle TCC_ADD_SYSINCLUDE_PATH;
    static final MethodHandle TCC_DEFINE_SYMBOL;
    static final MethodHandle TCC_UNDEFINE_SYMBOL;
    static final MethodHandle TCC_ADD_FILE;
    static final MethodHandle TCC_COMPILE_STRING;
    static final MethodHandle TCC_SET_OUTPUT_TYPE;
    static final MethodHandle TCC_ADD_LIBRARY_PATH;
    static final MethodHandle TCC_ADD_LIBRARY;
    static final MethodHandle TCC_ADD_SYMBOL;
    static final MethodHandle TCC_OUTPUT_FILE;
    static final MethodHandle TCC_RUN;
    static final MethodHandle TCC_RUN_MODE;
    static final MethodHandle TCC_RELOCATE;
    static final MethodHandle IMG_LOAD_FILE;
    static final MethodHandle IMG_LOAD_MEMORY;
    static final MethodHandle IMG_RUN;
    static final MethodHandle IMG_SYMBOL;
    static final MethodHandle IMG_FREE;
    static final MethodHandle IMG_LAST_ERROR;
    static final MethodHandle TCC_GET_SYMBOL;
    static final MethodHandle TCC_IO_CALLBACK;
    static final MethodHandle TCC_IO_FREE;

    /** 导出的 main 入口：tinyc_main 优先，无则 main；原生文件没有时为 null。 */
    static final MethodHandle MAIN;
    static final String MAIN_NAME;

    /** 带 IO 的 main 入口：tinyc_main_io；原生文件没有时为 null。 */
    static final MethodHandle MAIN_IO;

    /** libc 的 fflush，用于 main 调用返回后冲刷 C stdio；取不到时为 null。 */
    static final MethodHandle FFLUSH;

    private static final List<String> ARCH_32BIT =
            List.of("x86", "i386", "i486", "i586", "i686", "ia32", "arm");

    static {
        try {
            Path file;
            Path runtime;
            String propPath = System.getProperty("tinyc.native.path");
            if (propPath != null && !propPath.isBlank()) {
                HOST_TRIPLE = hostTriple();
                TARGET_TRIPLE = targetTriple(HOST_TRIPLE);
                OUTPUTS_JSON = null;
                file = Path.of(propPath).toAbsolutePath();
                if (!Files.isRegularFile(file)) {
                    throw new TccException("tinyc.native.path is not a file: " + file);
                }
                String libProp = System.getProperty("tinyc.lib.path");
                if (libProp != null && !libProp.isBlank()) {
                    runtime = Path.of(libProp).toAbsolutePath();
                } else {
                    Path parent = file.getParent();
                    runtime = parent != null && Files.isRegularFile(parent.resolve("libtcc1.a"))
                            ? parent : null;
                }
            } else {
                HOST_TRIPLE = hostTriple();
                TARGET_TRIPLE = targetTriple(HOST_TRIPLE);
                Combo combo = resolveCombination(HOST_TRIPLE, TARGET_TRIPLE);
                OUTPUTS_JSON = combo.outputsJson();
                Path cache = ensureCombination(combo);
                file = cache.resolve(combo.binary);
                // 运行时目录（tcc_set_lib_path 的 {B} 基准）以清单的
                // libPath 为准：ELF/Mach-O 目标是 sysroot 的 lib/tcc，
                // PE 目标高一层（lib/tcc/win32，其搜索路径是
                // {B}/lib 与 {B}/include）。清单缺该字段时回退旧值。
                runtime = combo.libPath() != null
                        ? cache.resolve(combo.libPath())
                        : cache.resolve(combo.sysroot).resolve("lib").resolve("tcc");
            }
            FILE = file;
            RUNTIME_DIR = runtime;

            // On macOS the loadable image is the dylib embedded in
            // the dual-form file, not the executable itself (see
            // extractEmbeddedDylib). Any extraction failure falls
            // back to the dual file, so this cannot break the
            // symbols that resolve today. With TINYC_DARWIN_DEBUG
            // set, the load prints which file was actually loaded
            // and, on fallback, why the extraction failed - without
            // it the two cases are indistinguishable in a consumer
            // log.
            Path loadFile = file;
            if (System.getProperty("os.name", "").contains("Mac")) {
                ExtractResult d = extractEmbeddedDylibDetailed(file);
                if (System.getenv("TINYC_DARWIN_DEBUG") != null
                        && !System.getenv("TINYC_DARWIN_DEBUG").isEmpty()) {
                    System.err.println("tinyc: darwin load: "
                            + (d.path != null ? d.path : file)
                            + " (" + (d.extracted ? "extracted dylib" : "fallback to dual")
                            + ": " + d.reason + ")");
                }
                if (d.path != null) {
                    loadFile = d.path;
                }
            }
            SymbolLookup lookup = SymbolLookup.libraryLookup(loadFile.toString(), Arena.global());
            Linker linker = Linker.nativeLinker();

            // Windows 上双形态文件是被当作库加载的 EXE：加载器不跑它的
            // 进程入口，映像导入表由 tinyc_init 在首次调用前自绑定，必须
            // 赶在绑定其它句柄之前先调用一次。其余宿主的映像初始化由
            // 加载器完成，也没有这个导出，跳过不改变行为。宿主判断读
            // os.name 本身，不受 triple 覆盖（宿主模拟）影响。
            if (System.getProperty("os.name", "").contains("Windows")) {
                MemorySegment initSeg = lookup.find("tinyc_init").orElse(null);
                if (initSeg != null) {
                    int rc;
                    try {
                        rc = (int) linker
                                .downcallHandle(initSeg, FunctionDescriptor.of(JAVA_INT))
                                .invokeExact();
                    } catch (Throwable t) {
                        throw new TccException("failed to call tinyc_init in " + FILE, t);
                    }
                    if (rc != 0) {
                        throw new TccException("tinyc_init failed with code " + rc + " in " + FILE);
                    }
                }
            }

            FunctionDescriptor ptr = FunctionDescriptor.of(ADDRESS);
            FunctionDescriptor vA = FunctionDescriptor.ofVoid(ADDRESS);
            FunctionDescriptor vAA = FunctionDescriptor.ofVoid(ADDRESS, ADDRESS);
            FunctionDescriptor iAA = FunctionDescriptor.of(JAVA_INT, ADDRESS, ADDRESS);

            TCC_NEW = required(linker, lookup, "tcc_new", ptr);
            TCC_DELETE = required(linker, lookup, "tcc_delete", vA);
            TCC_SET_LIB_PATH = required(linker, lookup, "tcc_set_lib_path", vAA);
            TCC_SET_ERROR_FUNC = required(linker, lookup, "tcc_set_error_func",
                    FunctionDescriptor.ofVoid(ADDRESS, ADDRESS, ADDRESS));
            TCC_SET_SVC_IMAGE_PROVIDER = optional(linker, lookup,
                    "tcc_set_svc_image_provider",
                    FunctionDescriptor.ofVoid(ADDRESS, ADDRESS));
            TCC_SET_IO = required(linker, lookup, "tcc_set_io", vAA);
            TCC_SET_OPTIONS = required(linker, lookup, "tcc_set_options", iAA);
            TCC_ADD_INCLUDE_PATH = required(linker, lookup, "tcc_add_include_path", iAA);
            TCC_ADD_SYSINCLUDE_PATH = required(linker, lookup, "tcc_add_sysinclude_path", iAA);
            TCC_DEFINE_SYMBOL = required(linker, lookup, "tcc_define_symbol",
                    FunctionDescriptor.ofVoid(ADDRESS, ADDRESS, ADDRESS));
            TCC_UNDEFINE_SYMBOL = required(linker, lookup, "tcc_undefine_symbol", vAA);
            TCC_ADD_FILE = required(linker, lookup, "tcc_add_file", iAA);
            TCC_COMPILE_STRING = required(linker, lookup, "tcc_compile_string", iAA);
            TCC_SET_OUTPUT_TYPE = required(linker, lookup, "tcc_set_output_type",
                    FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT));
            TCC_ADD_LIBRARY_PATH = required(linker, lookup, "tcc_add_library_path", iAA);
            TCC_ADD_LIBRARY = required(linker, lookup, "tcc_add_library", iAA);
            TCC_ADD_SYMBOL = required(linker, lookup, "tcc_add_symbol",
                    FunctionDescriptor.of(JAVA_INT, ADDRESS, ADDRESS, ADDRESS));
            TCC_OUTPUT_FILE = required(linker, lookup, "tcc_output_file", iAA);
            TCC_RUN = optional(linker, lookup, "tcc_run",
                    FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, ADDRESS));
            TCC_RUN_MODE = optional(linker, lookup, "tcc_run_mode",
                    FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, JAVA_INT,
                            ADDRESS, ADDRESS));
            IMG_LOAD_FILE = optional(linker, lookup, "tinyc_image_load_file",
                    FunctionDescriptor.of(ADDRESS, ADDRESS));
            IMG_LOAD_MEMORY = optional(linker, lookup, "tinyc_image_load_memory",
                    FunctionDescriptor.of(ADDRESS, ADDRESS, JAVA_LONG, ADDRESS));
            IMG_RUN = optional(linker, lookup, "tinyc_image_run",
                    FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, JAVA_INT,
                            ADDRESS, ADDRESS));
            IMG_SYMBOL = optional(linker, lookup, "tinyc_image_symbol",
                    FunctionDescriptor.of(ADDRESS, ADDRESS, ADDRESS));
            IMG_FREE = optional(linker, lookup, "tinyc_image_free", vA);
            IMG_LAST_ERROR = optional(linker, lookup, "tinyc_image_last_error",
                    FunctionDescriptor.of(ADDRESS));
            TCC_RELOCATE = optional(linker, lookup, "tcc_relocate",
                    FunctionDescriptor.of(JAVA_INT, ADDRESS));
            TCC_GET_SYMBOL = required(linker, lookup, "tcc_get_symbol",
                    FunctionDescriptor.of(ADDRESS, ADDRESS, ADDRESS));
            TCC_IO_CALLBACK = required(linker, lookup, "tcc_io_callback",
                    FunctionDescriptor.of(ADDRESS, ADDRESS, ADDRESS, ADDRESS, ADDRESS));
            TCC_IO_FREE = required(linker, lookup, "tcc_io_free", vA);

            MemorySegment mainSeg = lookup.find("tinyc_main").orElse(null);
            String mainName = "tinyc_main";
            if (mainSeg == null) {
                mainSeg = lookup.find("main").orElse(null);
                mainName = "main";
            }
            MAIN = mainSeg != null
                    ? linker.downcallHandle(mainSeg, FunctionDescriptor.of(JAVA_INT, JAVA_INT, ADDRESS))
                    : null;
            MAIN_NAME = MAIN != null ? mainName : null;

            MAIN_IO = lookup.find("tinyc_main_io")
                    .map(seg -> linker.downcallHandle(seg,
                            FunctionDescriptor.of(JAVA_INT, JAVA_INT, ADDRESS, ADDRESS)))
                    .orElse(null);

            FFLUSH = linker.defaultLookup().find("fflush")
                    .map(seg -> linker.downcallHandle(seg, FunctionDescriptor.of(JAVA_INT, ADDRESS)))
                    .orElse(null);

            // 轮 213：注册服务镜像提供者（tcc_set_svc_image_provider）。
            // 平坦链接引用服务面而镜像不在库路径里时，编译器回调用它
            // 按需备齐 svcimg 组件；原生文件没有该符号（旧版本）时
            // 跳过，链接保持原有点名报错。stub 钉在全局 arena 上，
            // 进程级注册一次。
            if (TCC_SET_SVC_IMAGE_PROVIDER != null) {
                try {
                    MemorySegment stub = TccIoUpcalls.svcImageStub(Arena.global());
                    TCC_SET_SVC_IMAGE_PROVIDER.invokeExact(MemorySegment.NULL, stub);
                } catch (Throwable t) {
                    throw new TccException(
                            "failed to register the service image provider", t);
                }
            }
        } catch (IOException e) {
            throw new TccException("failed to prepare TinyC native file", e);
        }
    }

    private Native() {
    }

    private static MethodHandle required(Linker linker, SymbolLookup lookup,
                                         String name, FunctionDescriptor descriptor) {
        MemorySegment seg = lookup.find(name)
                .orElseThrow(() -> new TccException("native symbol not found: " + name + " in " + FILE));
        return linker.downcallHandle(seg, descriptor);
    }

    /** 交叉变体（host != target）不导出 tcc_relocate/tcc_run：把目标代码
     * 重定位进本进程只有原生组合成立。这两个符号缺失时返回 null，
     * 由会话层在调用点给出指名错误。 */
    private static MethodHandle optional(Linker linker, SymbolLookup lookup,
                                         String name, FunctionDescriptor descriptor) {
        return lookup.find(name)
                .map(seg -> linker.downcallHandle(seg, descriptor))
                .orElse(null);
    }

    // ------------------------------------------------------------ triple 探测

    private static String check64Bit(String triple, String what) {
        String arch = triple.split("-", 2)[0].toLowerCase();
        if (ARCH_32BIT.contains(arch) || arch.startsWith("armv")) {
            throw new TccException("tinyc: 32-bit hosts are not supported (" + what
                    + " triple: " + triple + "); tinyc ships 64-bit host binaries only");
        }
        return triple;
    }

    /** 宿主 triple：环境变量 TINYC_HOST_TRIPLE（或系统属性 tinyc.host.triple）
     * 覆盖探测结果，供测试模拟其它宿主。 */
    static String hostTriple() {
        String override = System.getenv("TINYC_HOST_TRIPLE");
        if (override == null || override.isBlank()) {
            override = System.getProperty("tinyc.host.triple");
        }
        if (override != null && !override.isBlank()) {
            return check64Bit(override.trim(), "host");
        }
        String os = System.getProperty("os.name", "");
        String arch = System.getProperty("os.arch", "").toLowerCase();
        if (ARCH_32BIT.contains(arch) || arch.startsWith("armv")) {
            throw new TccException("tinyc: 32-bit hosts are not supported (os.arch: "
                    + arch + "); tinyc ships 64-bit host binaries only");
        }
        if (os.contains("Linux")) {
            return switch (arch) {
                case "amd64", "x86_64" -> "x86_64-linux-gnu";
                case "aarch64" -> "aarch64-linux-gnu";
                case "riscv64" -> "riscv64-linux-gnu";
                default -> throw new TccException("tinyc: unsupported host arch: " + arch);
            };
        }
        if (os.contains("Windows")) {
            if (arch.equals("amd64") || arch.equals("x86_64")) return "x86_64-w64-mingw32";
            throw new TccException("tinyc: unsupported host arch: " + arch);
        }
        if (os.contains("Mac OS X") || os.contains("Darwin")) {
            if (arch.equals("aarch64")) return "arm64-apple-darwin";
            if (arch.equals("x86_64") || arch.equals("amd64")) return "x86_64-apple-darwin";
            throw new TccException("tinyc: unsupported host arch: " + arch);
        }
        throw new TccException("tinyc: unsupported host OS: " + os);
    }

    static String targetTriple(String host) {
        String override = System.getenv("TINYC_TARGET_TRIPLE");
        if (override == null || override.isBlank()) {
            override = System.getProperty("tinyc.target.triple");
        }
        if (override != null && !override.isBlank()) {
            return check64Bit(override.trim(), "target");
        }
        return host;
    }

    // ------------------------------------------------------------ 组合解析

    private record Combo(String host, String target, String binary, String sysroot,
                         String outputsJson, String libPath, String libtcc1) {
    }

    private static Combo resolveCombination(String host, String target) throws IOException {
        List<Combo> combos = readManifest();
        for (Combo c : combos) {
            if (c.host().equals(host) && c.target().equals(target)) {
                return c;
            }
        }
        StringBuilder available = new StringBuilder();
        for (Combo c : combos) {
            if (available.length() > 0) available.append(", ");
            available.append(c.host()).append(" x ").append(c.target());
        }
        throw new TccException("tinyc: no native build for host " + host + " / target "
                + target + " in this package; available combinations: "
                + (available.length() == 0 ? "none" : available));
    }

    /** classpath 上 packaging-manifest.json 的全文（组合解析与组件
     * 解析共用，只读一次）。清单由 packaging/stage_layout.py 生成、
     * packaging/components.py 改写（组合状态与 components 节）。 */
    private static String manifestTextCache;

    private static String manifestText() throws IOException {
        if (manifestTextCache != null) return manifestTextCache;
        try (InputStream in = Native.class.getResourceAsStream("/packaging-manifest.json")) {
            if (in == null) {
                throw new TccException("packaging-manifest.json not found on classpath, "
                        + "and tinyc.native.path is not set");
            }
            manifestTextCache = new String(in.readAllBytes(), StandardCharsets.UTF_8);
        }
        return manifestTextCache;
    }

    /** 读 classpath 上的 packaging-manifest.json，取出 combinations 数组。
     * 组合对象的值可含嵌套数组与
     * 对象（如 isa 字段的对象值、outputs 对象），截取数组与对象边界时按
     * 嵌套深度扫描，字符串字面量内的括号不计数。 */
    private static List<Combo> readManifest() throws IOException {
        String text = manifestText();
        int start = text.indexOf("\"combinations\"");
        if (start < 0) throw new TccException("packaging-manifest.json has no combinations");
        int arrayStart = text.indexOf('[', start);
        if (arrayStart < 0) {
            throw new TccException("packaging-manifest.json: malformed combinations");
        }
        String body = text.substring(arrayStart + 1, jsonValueEnd(text, arrayStart) - 1);
        List<Combo> combos = new ArrayList<>();
        int i = 0;
        while (true) {
            int objStart = body.indexOf('{', i);
            if (objStart < 0) break;
            int objEnd = jsonValueEnd(body, objStart);
            String obj = body.substring(objStart, objEnd);
            combos.add(new Combo(jsonField(obj, "host"), jsonField(obj, "target"),
                    jsonField(obj, "binary"), jsonField(obj, "sysroot"),
                    jsonRawValue(obj, "outputs"),
                    jsonFieldOrNull(obj, "libPath"),
                    jsonFieldOrNull(obj, "libtcc1")));
            i = objEnd;
        }
        return combos;
    }

    /** text[start] 处的 JSON 对象/数组值的结束下标（不含）：按嵌套深度
     * 扫描，字符串字面量内的括号不计数，反斜杠转义跳过下一字符。 */
    private static int jsonValueEnd(String text, int start) {
        int depth = 0;
        boolean inString = false;
        for (int i = start; i < text.length(); i++) {
            char ch = text.charAt(i);
            if (inString) {
                if (ch == '\\') i++;
                else if (ch == '"') inString = false;
            } else if (ch == '"') {
                inString = true;
            } else if (ch == '{' || ch == '[') {
                depth++;
            } else if (ch == '}' || ch == ']') {
                if (--depth == 0) return i + 1;
            }
        }
        throw new TccException("packaging-manifest.json: unterminated JSON value");
    }

    /** 提取字段的原始 JSON 值片段（字符串/数组/对象/标量），找不到返回 null。 */
    private static String jsonRawValue(String obj, String key) {
        String needle = "\"" + key + "\"";
        int at = obj.indexOf(needle);
        if (at < 0) return null;
        int colon = obj.indexOf(':', at + needle.length());
        if (colon < 0) return null;
        int i = colon + 1;
        while (i < obj.length() && Character.isWhitespace(obj.charAt(i))) i++;
        if (i >= obj.length()) return null;
        char first = obj.charAt(i);
        if (first == '"') {
            int end = obj.indexOf('"', i + 1);
            return end < 0 ? null : obj.substring(i, end + 1);
        }
        if (first == '{' || first == '[') {
            return obj.substring(i, jsonValueEnd(obj, i));
        }
        int end = i;
        while (end < obj.length() && ",}]".indexOf(obj.charAt(end)) < 0) end++;
        return obj.substring(i, end).trim();
    }

    /** 可选字符串字段：缺失或不是字符串时返回 null（与 jsonField 的
     * 必填语义相对）。 */
    private static String jsonFieldOrNull(String obj, String key) {
        String raw = jsonRawValue(obj, key);
        if (raw == null || raw.length() < 2 || raw.charAt(0) != '"') return null;
        return raw.substring(1, raw.length() - 1);
    }

    private static String jsonField(String obj, String key) {
        String needle = "\"" + key + "\"";
        int at = obj.indexOf(needle);
        if (at < 0) throw new TccException("packaging-manifest.json: missing field " + key);
        int colon = obj.indexOf(':', at + needle.length());
        int q1 = obj.indexOf('"', colon + 1);
        int q2 = obj.indexOf('"', q1 + 1);
        if (colon < 0 || q1 < 0 || q2 < 0) {
            throw new TccException("packaging-manifest.json: malformed field " + key);
        }
        return obj.substring(q1 + 1, q2);
    }

    /** 发行版本，来自 build 时写进 jar 的 tinyc-native.properties 的
     * distribution 行（组件归档名与缓存键用它；version 行是内核版本，
     * 两者不要混）。 */
    private static String distributionVersion() {
        Properties p = new Properties();
        try (InputStream in = Native.class.getResourceAsStream("/tinyc-native.properties")) {
            if (in != null) p.load(in);
        } catch (IOException e) {
            throw new TccException("cannot read tinyc-native.properties", e);
        }
        return p.getProperty("distribution", "unknown");
    }

    // ------------------------------------------------------------ 组件获取
    /* 轮 212：jar 不带原生文件，组合在清单里标 component。本节把组合的
     * compiler 组件与目标 sysroot 组件备齐到共享组件缓存：标记
     * .components/<name>.json 里的 sha256 与清单一致、且载荷在位，才算
     * 在位；否则从清单 components 节的 baseUrl 下载归档（环境变量
     * TINYC_COMPONENT_BASE_URL 覆盖 baseUrl、TINYC_COMPONENT_CACHE
     * 覆盖缓存基目录，都是部署配置，不是用户步骤），验 sha256 后解压
     * 进缓存根、标记最后写。downloads/ 里已有归档（先前下载的，或获取
     * 失败后按报错里的手动步骤放入的）同样先验哈希再用。获取失败抛
     * TccException：点名组件、试过的 URL 与原因，并附手动步骤。 */

    private record ComponentItem(String name, String file, String sha256) {
    }

    private record ComponentsInfo(String version, String baseUrl,
                                  List<ComponentItem> items) {
        ComponentItem find(String name) {
            for (ComponentItem it : items) {
                if (it.name().equals(name)) return it;
            }
            return null;
        }
    }

    private static ComponentsInfo componentsInfoCache;

    private static ComponentsInfo componentsInfo() throws IOException {
        if (componentsInfoCache != null) return componentsInfoCache;
        String raw = jsonRawValue(manifestText(), "components");
        if (raw == null) {
            throw new TccException("tinyc: the packaging manifest has no "
                    + "components section; the package is incomplete");
        }
        String itemsRaw = jsonRawValue(raw, "items");
        List<ComponentItem> items = new ArrayList<>();
        if (itemsRaw != null) {
            int i = 0;
            while (true) {
                int objStart = itemsRaw.indexOf('{', i);
                if (objStart < 0) break;
                int objEnd = jsonValueEnd(itemsRaw, objStart);
                String obj = itemsRaw.substring(objStart, objEnd);
                items.add(new ComponentItem(jsonField(obj, "name"),
                        jsonField(obj, "file"), jsonField(obj, "sha256")));
                i = objEnd;
            }
        }
        componentsInfoCache = new ComponentsInfo(jsonField(raw, "version"),
                jsonField(raw, "baseUrl"), items);
        return componentsInfoCache;
    }

    /** 共享组件缓存根：$TINYC_COMPONENT_CACHE/<发行版本>，或 OS 缓存
     * 基目录（Linux $XDG_CACHE_HOME 或 ~/.cache、macOS
     * ~/Library/Caches、Windows %LOCALAPPDATA%）下 tinyc/<发行版本>。
     * 根内是统一布局，另有 downloads/ 与 .components/。 */
    private static Path componentCacheRoot() throws IOException {
        String version = componentsInfo().version();
        String env = System.getenv("TINYC_COMPONENT_CACHE");
        if (env != null && !env.isBlank()) return Path.of(env, version);
        String os = System.getProperty("os.name", "");
        String home = System.getProperty("user.home");
        Path base;
        if (os.contains("Mac")) {
            base = Path.of(home, "Library", "Caches");
        } else if (os.contains("Windows")) {
            String la = System.getenv("LOCALAPPDATA");
            base = la != null && !la.isBlank()
                    ? Path.of(la) : Path.of(home, "AppData", "Local");
        } else {
            String xdg = System.getenv("XDG_CACHE_HOME");
            base = xdg != null && !xdg.isBlank()
                    ? Path.of(xdg) : Path.of(home, ".cache");
        }
        return base.resolve("tinyc").resolve(version);
    }

    private static Path ensureCombination(Combo combo) throws IOException {
        Path cache = componentCacheRoot();
        ComponentsInfo info = componentsInfo();
        ensureComponent(info, cache,
                "comp-" + combo.host() + "-" + combo.target(),
                cache.resolve(combo.binary()));
        ensureComponent(info, cache, "sysroot-" + combo.target(),
                cache.resolve(combo.sysroot()));
        Path binary = cache.resolve(combo.binary());
        if (!Files.isRegularFile(binary)) {
            throw new TccException("native file not found after component "
                    + "fetch: " + combo.binary());
        }
        if (!binary.toFile().setExecutable(true)) {
            throw new TccException("cannot mark native file executable: " + binary);
        }
        return cache;
    }

    private static void ensureComponent(ComponentsInfo info, Path cache,
                                        String name, Path payload)
            throws IOException {
        ComponentItem item = info.find(name);
        if (item == null) {
            throw new TccException("tinyc: the packaging manifest's "
                    + "components section has no entry " + name
                    + "; the package is incomplete");
        }
        Path marker = cache.resolve(".components").resolve(name + ".json");
        if (Files.isRegularFile(marker) && Files.exists(payload)) {
            String recorded = jsonFieldOrNull(
                    Files.readString(marker), "sha256");
            if (item.sha256().equals(recorded)) return;
        }
        fetchComponent(info, item, cache);
    }

    private static void fetchComponent(ComponentsInfo info, ComponentItem item,
                                       Path cache) throws IOException {
        String baseUrl = System.getenv("TINYC_COMPONENT_BASE_URL");
        if (baseUrl == null || baseUrl.isBlank()) baseUrl = info.baseUrl();
        String url = baseUrl.replaceAll("/+$", "") + "/" + item.file();
        Path downloads = cache.resolve("downloads");
        Files.createDirectories(downloads);
        Path archive = downloads.resolve(item.file());
        try {
            if (!Files.isRegularFile(archive)) {
                Path tmp = downloads.resolve(
                        item.file() + ".tmp-" + ProcessHandle.current().pid());
                try {
                    download(url, tmp);
                    moveIntoPlace(tmp, archive);
                } catch (IOException | RuntimeException e) {
                    Files.deleteIfExists(tmp);
                    throw new TccException("download of component "
                            + item.name() + " failed: " + e.getMessage(), e);
                }
            }
            String digest = sha256File(archive);
            if (!digest.equals(item.sha256())) {
                throw new TccException("component " + item.name()
                        + ": sha256 mismatch for " + archive + ": expected "
                        + item.sha256() + ", got " + digest
                        + "; the file is not used");
            }
            extractTarGz(archive, cache);
        } catch (TccException e) {
            throw new TccException(e.getMessage()
                    + "\nTo install it manually: download " + url
                    + " and place the file at " + archive + ", then retry - "
                    + "the archive is verified against the sha256 recorded "
                    + "in the packaging manifest before it is used. "
                    + "A different download mirror can be configured with "
                    + "the TINYC_COMPONENT_BASE_URL deployment setting.", e);
        }
        Path markerDir = cache.resolve(".components");
        Files.createDirectories(markerDir);
        Files.writeString(markerDir.resolve(item.name() + ".json"),
                "{\"name\": \"" + item.name() + "\", \"file\": \""
                        + item.file() + "\", \"sha256\": \""
                        + item.sha256() + "\"}\n");
    }

    // ------------------------------------------------------------ 服务镜像提供者
    /* 轮 213：服务镜像是独立组件 svcimg-<arch>-none，只在平坦程序真
     * 引用服务面时才取。编译器在库路径里找不到镜像时回调这里注册的
     * 提供者（tcc_set_svc_image_provider，经 TccIoUpcalls 的 upcall
     * 跳板进来）：按当前目标把 svcimg 组件备齐到共享缓存，返回缓存
     * 里镜像文件的路径，编译器自拷到产物旁。获取失败不能以异常穿
     * C 边界：错误存进 svcFetchError，链接按原有点名报错失败，随后
     * 由驱动调用（TccSession.outputFile / TinyC.runCli）在编译失败
     * 后取出浮现，形状与其它组件获取失败一致。返回的路径字符串钉
     * 在全局 arena 上（svcPathSeg 持有），有效期到下一次提供者调用，
     * 与 libtcc.h 的提供者契约一致。 */

    private static volatile String svcFetchError;
    private static MemorySegment svcPathSeg;

    static String takeSvcFetchError() {
        String e = svcFetchError;
        svcFetchError = null;
        return e;
    }

    static void clearSvcFetchError() {
        svcFetchError = null;
    }

    static MemorySegment serviceImagePath(String imgname) {
        try {
            String target = TARGET_TRIPLE;
            if (!target.endsWith("-none")) return MemorySegment.NULL;
            // 部署单元一对：peer 服务镜像与其分区计划，
            // 编译器按名索取其中任一。
            String arch = target.substring(
                    0, target.length() - "-none".length());
            if (!imgname.equals("service-" + arch + "-peer-none.img")
                    && !imgname.equals("peerplan-" + arch + ".bin")) {
                return MemorySegment.NULL;
            }
            ComponentsInfo info = componentsInfo();
            Path cache = componentCacheRoot();
            Path img = cache.resolve("sysroot").resolve(target)
                    .resolve("lib").resolve("tcc").resolve(imgname);
            ensureComponent(info, cache, "svcimg-" + target, img);
            if (!Files.isRegularFile(img)) return MemorySegment.NULL;
            svcPathSeg = cstr(Arena.global(), img.toString());
            return svcPathSeg;
        } catch (Throwable t) {
            svcFetchError = t instanceof TccException ? t.getMessage()
                    : "tinyc: service image fetch failed: " + t.getMessage();
            return MemorySegment.NULL;
        }
    }

    private static void download(String url, Path dest) throws IOException {
        if (url.startsWith("file:")) {
            try {
                Files.copy(Path.of(java.net.URI.create(url)), dest,
                        StandardCopyOption.REPLACE_EXISTING);
            } catch (IllegalArgumentException e) {
                throw new IOException("cannot read " + url + ": "
                        + e.getMessage(), e);
            }
            return;
        }
        java.net.http.HttpClient client = java.net.http.HttpClient.newBuilder()
                .followRedirects(java.net.http.HttpClient.Redirect.NORMAL)
                .connectTimeout(java.time.Duration.ofSeconds(30))
                .build();
        java.net.http.HttpRequest req = java.net.http.HttpRequest.newBuilder()
                .uri(java.net.URI.create(url))
                .header("User-Agent", "tinyc-component-fetch")
                .timeout(java.time.Duration.ofSeconds(120))
                .GET().build();
        java.net.http.HttpResponse<Path> resp;
        try {
            resp = client.send(req, java.net.http.HttpResponse
                    .BodyHandlers.ofFile(dest));
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new IOException("interrupted fetching " + url, e);
        }
        if (resp.statusCode() != 200) {
            Files.deleteIfExists(dest);
            throw new IOException("HTTP " + resp.statusCode() + " for " + url);
        }
    }

    private static void moveIntoPlace(Path tmp, Path dest) throws IOException {
        try {
            Files.move(tmp, dest, StandardCopyOption.ATOMIC_MOVE,
                    StandardCopyOption.REPLACE_EXISTING);
        } catch (AtomicMoveNotSupportedException e) {
            Files.move(tmp, dest, StandardCopyOption.REPLACE_EXISTING);
        }
    }

    private static String sha256File(Path p) throws IOException {
        MessageDigest md;
        try {
            md = MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new TccException("SHA-256 unavailable", e);
        }
        try (InputStream in = Files.newInputStream(p)) {
            byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) >= 0) md.update(buf, 0, n);
        }
        return java.util.HexFormat.of().formatHex(md.digest());
    }

    /* 手写 tar 读取（ustar + GNU longname 'L' + pax 'x' 的 path 记录），
     * 与 packaging/components.py 产出的归档形状对齐。绝对路径与 ..
     * 条目拒绝：归档永远不写出缓存根之外。 */
    private static void extractTarGz(Path archive, Path cacheRoot)
            throws IOException {
        byte[] gz = Files.readAllBytes(archive);
        byte[] tar;
        try (var gin = new java.util.zip.GZIPInputStream(
                new java.io.ByteArrayInputStream(gz))) {
            tar = gin.readAllBytes();
        }
        int off = 0;
        String longName = null;
        String paxPath = null;
        while (off + 512 <= tar.length) {
            boolean zero = true;
            for (int i = off; i < off + 512; i++) {
                if (tar[i] != 0) { zero = false; break; }
            }
            if (zero) break;
            String name = tarText(tar, off, 100);
            int mode = tarOctal(tar, off + 100, 8);
            int size = tarOctal(tar, off + 124, 12);
            char type = (char) tar[off + 156];
            String prefix = tarText(tar, off + 345, 155);
            if (!prefix.isEmpty()) name = prefix + "/" + name;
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
                        || List.of(finalName.split("/")).contains("..")) {
                    throw new TccException("unsafe path in component "
                            + "archive: " + finalName);
                }
                Path dest = cacheRoot.resolve(finalName);
                Files.createDirectories(dest.getParent());
                Files.write(dest, Arrays.copyOfRange(
                        tar, dataStart, dataStart + size));
                if ((mode & 0100) != 0) dest.toFile().setExecutable(true);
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
        while (end < off + len && tar[end] != 0) end++;
        return new String(tar, off, end - off, StandardCharsets.UTF_8);
    }

    private static int tarOctal(byte[] tar, int off, int len) {
        String s = tarText(tar, off, len).trim();
        return s.isEmpty() ? 0 : Integer.parseInt(s, 8);
    }

    /* macOS dual-form extraction (mach-o/loader.h): the loadable
     * image is the library form the dual-form file carries as its
     * (__TINYC,__dylib) section, not the Mach-O executable itself.
     * dyld loads the executable and most of its exports resolve, but
     * tcc_run_mode does not resolve through the foreign linker even
     * though dyld_info lists _tcc_run_mode in the executable's
     * export trie (CI runs 46448380892 and 46469456373); the
     * tinyc_image_* symbols, which like tcc_run_mode have no
     * internal caller, are in the same case. So on macOS extract
     * those bytes to a cache file and load that real dylib instead,
     * exactly as the macOS bundle's extract_dylib glue and its
     * C/Python host tests do. Returns the extracted dylib path, or
     * null on any failure - the caller then falls back to the dual
     * file itself. Layout: mach_header_64 (32 bytes), then load
     * commands; a LC_SEGMENT_64 (72 bytes) carries its section_64
     * array (80 bytes each) right after it; section_64 has size at
     * +40 and file offset at +48. */
    private static final int MH_MAGIC_64 = (int) 0xfeedfacfL;
    private static final int MH_DYLIB = 0x6;
    private static final int LC_SEGMENT_64 = 0x19;

    /* Locate the (__TINYC,__dylib) section of a 64-bit Mach-O file:
     * {offset, size} in file bytes, or null when the file is not a
     * Mach-O executable carrying the embedded dylib. */
    static long[] findEmbeddedDylibSection(byte[] buf) {
        if (buf.length < 32) {
            return null;
        }
        ByteBuffer bb = ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN);
        if (bb.getInt(0) != MH_MAGIC_64) {
            return null;
        }
        int ncmds = bb.getInt(16);
        int off = 32;
        for (int i = 0; i < ncmds; i++) {
            if (off + 8 > buf.length) {
                return null;
            }
            int cmd = bb.getInt(off);
            int cmdsize = bb.getInt(off + 4);
            if (cmdsize < 8 || off + cmdsize > buf.length) {
                return null;
            }
            if (cmd == LC_SEGMENT_64) {
                String segname = segmentName(bb, off + 8);
                int nsects = bb.getInt(off + 64);
                int sec = off + 72;
                for (int j = 0; j < nsects; j++) {
                    if (sec + 80 > buf.length) {
                        return null;
                    }
                    String sectname = segmentName(bb, sec);
                    if (segname.equals("__TINYC") && sectname.equals("__dylib")) {
                        long size = bb.getLong(sec + 40);
                        int offset = bb.getInt(sec + 48);
                        if (size == 0 || offset < 0 || offset + size > buf.length) {
                            return null;
                        }
                        return new long[]{offset, size};
                    }
                    sec += 80;
                }
            }
            off += cmdsize;
        }
        return null;
    }

    private static String segmentName(ByteBuffer bb, int off) {
        StringBuilder sb = new StringBuilder(16);
        for (int i = 0; i < 16; i++) {
            byte b = bb.get(off + i);
            if (b == 0) {
                break;
            }
            sb.append((char) (b & 0xff));
        }
        return sb.toString();
    }

    /* Whether a byte range is a 64-bit Mach-O dylib (magic + filetype). */
    static boolean isMachODylib(byte[] buf, int off, int size) {
        if (size < 32 || off < 0 || off + size > buf.length) {
            return false;
        }
        ByteBuffer bb = ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN);
        return bb.getInt(off) == MH_MAGIC_64 && bb.getInt(off + 12) == MH_DYLIB;
    }

    /* Outcome of a macOS dylib extraction, spelled out: path is the
     * cache file when extracted is true, null otherwise; reason is
     * one of 'extracted', 'cached', 'read-failed', 'not-a-macho',
     * 'no-dylib-section', 'bad-dylib-magic', 'hash-failed',
     * 'cache-write-failed'. */
    static final class ExtractResult {
        final Path path;
        final boolean extracted;
        final String reason;

        ExtractResult(Path path, boolean extracted, String reason) {
            this.path = path;
            this.extracted = extracted;
            this.reason = reason;
        }
    }

    static Path extractEmbeddedDylib(Path dual) {
        return extractEmbeddedDylib(dual,
                Path.of(System.getProperty("java.io.tmpdir"), "tinyc-dylib"));
    }

    /* Extract the embedded dylib of a dual-form file to a cache file
     * named by the dual file's content hash, and return its path;
     * null on any failure. The write is atomic (temp file + move)
     * and an already extracted file of the right size is reused. */
    static Path extractEmbeddedDylib(Path dual, Path cacheDir) {
        return extractEmbeddedDylibDetailed(dual, cacheDir).path;
    }

    static ExtractResult extractEmbeddedDylibDetailed(Path dual) {
        return extractEmbeddedDylibDetailed(dual,
                Path.of(System.getProperty("java.io.tmpdir"), "tinyc-dylib"));
    }

    /* Same extraction, with the outcome spelled out (see
     * ExtractResult). extractEmbeddedDylib above is this function
     * with the reason discarded, so the two can never disagree. The
     * caller prints the reason only when TINYC_DARWIN_DEBUG is set,
     * so normal output stays clean while a failing CI run can say
     * whether the consumer loaded the extracted dylib or fell back
     * to the dual file itself - and why. */
    static ExtractResult extractEmbeddedDylibDetailed(Path dual, Path cacheDir) {
        byte[] buf;
        try {
            buf = Files.readAllBytes(dual);
        } catch (IOException | RuntimeException e) {
            return new ExtractResult(null, false, "read-failed");
        }
        if (buf.length < 32) {
            return new ExtractResult(null, false, "not-a-macho");
        }
        ByteBuffer bb0 = ByteBuffer.wrap(buf).order(ByteOrder.LITTLE_ENDIAN);
        if (bb0.getInt(0) != MH_MAGIC_64) {
            return new ExtractResult(null, false, "not-a-macho");
        }
        long[] sect = findEmbeddedDylibSection(buf);
        if (sect == null) {
            return new ExtractResult(null, false, "no-dylib-section");
        }
        long offset = sect[0];
        long size = sect[1];
        if (!isMachODylib(buf, (int) offset, (int) size)) {
            return new ExtractResult(null, false, "bad-dylib-magic");
        }
        String hash;
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(buf);
            char[] hex = "0123456789abcdef".toCharArray();
            StringBuilder sb = new StringBuilder(16);
            for (int i = 0; i < 8; i++) {
                int b = digest[i] & 0xff;
                sb.append(hex[b >>> 4]).append(hex[b & 0x0f]);
            }
            hash = sb.toString();
        } catch (NoSuchAlgorithmException e) {
            return new ExtractResult(null, false, "hash-failed");
        }
        Path out = cacheDir.resolve("libtinyc-" + hash + ".dylib");
        try {
            if (Files.isRegularFile(out) && Files.size(out) == size) {
                return new ExtractResult(out, true, "cached");
            }
            Files.createDirectories(cacheDir);
            Path tmp = out.resolveSibling(
                    out.getFileName() + ".tmp-" + ProcessHandle.current().pid());
            Files.write(tmp, Arrays.copyOfRange(buf, (int) offset, (int) (offset + size)));
            try {
                Files.move(tmp, out, StandardCopyOption.ATOMIC_MOVE);
            } catch (AtomicMoveNotSupportedException e) {
                Files.move(tmp, out, StandardCopyOption.REPLACE_EXISTING);
            }
        } catch (IOException | RuntimeException e) {
            return new ExtractResult(null, false, "cache-write-failed");
        }
        return new ExtractResult(out, true, "extracted");
    }

    /** 在给定 arena 里分配一个 C 字符串。 */
    static MemorySegment cstr(Arena arena, String s) {
        return arena.allocateFrom(s);
    }

    /** main 入口调用返回后冲刷 C stdio（正常执行链里由 exit 完成的那一步）。 */
    static void flushStdio() {
        if (FFLUSH != null) {
            try {
                FFLUSH.invokeExact(MemorySegment.NULL);
            } catch (Throwable ignored) {
                // 冲刷失败不影响退出码语义
            }
        }
    }
}
