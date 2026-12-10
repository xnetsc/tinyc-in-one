# TinyC Java 服务器包

[English](README.md) | **简体中文**

TinyC 编译器的 Java 绑定：用 Panama FFM 直接调 libtcc 的 C ABI，不经 JNI，
不带额外原生件（绑定层是纯 Java，原生侧只有 TCC 内核文件本身）。

## 要求

- JDK 22 或更新（Panama FFM 正式版；开发与测试在 JDK 25 上进行）。
- 运行时加 `--enable-native-access=ALL-UNNAMED`（JDK 24+ 对原生访问的要求）。

## Jar 布局

Jar 内是与 npm、Python 包相同的统一布局。按需打包改版后，Jar 不
再自带任何原生文件——只有绑定与打包清单，清单独列全部
(host, target) 组合与可下载组件：

```
tinyc.jar
├─ tinyc/*.class                 Panama 绑定、双入口封装、IO 跳板
├─ tinyc-native.properties       版本号
└─ packaging-manifest.json       (host, target) 组合清单与组件索引
```

每个组合——包括宿主自身组合——都走组件解析：每个目标一对组件
（编译器组件与 sysroot 组件），列在清单的 `components` 节里并带
sha256 哈希。第一次用到某个组合时，本包自动下载这两个组件、按
清单校验哈希、解压进共享的每用户组件缓存；之后的使用直接从缓存
解析。平坦目标的服务镜像是它自己的一个独立组件，不在 sysroot
组件里：只在编出的程序真正引用服务面时才下载，时点就是链接把
它放到产物旁边、形成部署单元的那一刻。运行时目录取清单的 `libPath` 字段，新会话自动以它调用
`tcc_set_lib_path`。组件的规范源是对应 GitHub Release 的附件；
部署可用 `TINYC_COMPONENT_BASE_URL` 设置把本包指向镜像源，用
`TINYC_COMPONENT_CACHE` 迁移缓存位置。宿主与目标可用环境变量
`TINYC_HOST_TRIPLE` / `TINYC_TARGET_TRIPLE` 覆盖（系统属性
`tinyc.host.triple` / `tinyc.target.triple` 亦可）。宿主与目标均为
64 位，32 位宿主直接报不支持。

## 原生文件来源

组件由 `packaging/components.py` 从主线构建（`../../build.sh`）产
出的单源目标内容切出，作为对应 GitHub Release 的附件发布；本目录
的 `build.sh` 只组装 Jar 本身，多宿主构建（`--fat`）时组装并集
清单。

## 用法

会话式 API（细粒度，对应 `tcc_*`）：

```java
try (TccSession s = TinyC.newSession()) {
    s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
    if (s.compileString("int add(int a, int b) { return a + b; }") != 0) {
        throw new IllegalStateException("compile failed");
    }
    s.relocate();
    MemorySegment fn = s.getSymbol("add");
    MethodHandle mh = TinyC.functionHandle(fn,
            FunctionDescriptor.of(JAVA_INT, JAVA_INT, JAVA_INT));
    int v = (int) mh.invokeExact(40, 2);   // 42
}
```

命令行式入口（粗粒度，参数与 tcc 命令行一致，返回退出码）：

```java
int rc = TinyC.runCli("-o", "hello", "hello.c");
```

`runCli` 调原生文件导出的真 main（`tinyc_main` 优先，无则 `main`）：
`argv[0]` 由封装层填原生文件的真实路径；已知运行时目录且参数中没有 `-B` 时
自动补 `-B<运行时目录>`；调用全程持锁串行，返回后冲刷 C stdio。
main 返回即返回，不结束宿主进程。

动态添加本地文件（真实路径直读，不拷贝）：

```java
s.addIncludePath("/home/user/mylib/include");      // 目录
s.addIncludePath("/opt/foo");                       // 单个头文件 /opt/foo/bar.h 取其父目录
s.addLibraryPath("/home/user/mylib/lib");
s.addFile("/home/user/mylib/libfoo.a");             // 单个库文件，不走 -l 搜索
```

开发/测试时可用系统属性绕过 Jar 解压，直接指定本地原生文件：

```
-Dtinyc.native.path=/path/to/tinyc -Dtinyc.lib.path=/path/to/runtime-dir
```

`tinyc.lib.path` 是含 `libtcc1.a` 与 `include/` 的目录；不给时若原生文件
同目录下有 `libtcc1.a` 就用该目录，再否则不自动设置 lib 路径。

## API 对照（libtcc.h）

| Java | C |
|---|---|
| `TinyC.newSession()` / `TccSession.close()` | `tcc_new` / `tcc_delete` |
| `setLibPath` | `tcc_set_lib_path` |
| `setOptions` | `tcc_set_options` |
| `addIncludePath` / `addSysincludePath` | `tcc_add_include_path` / `tcc_add_sysinclude_path` |
| `addLibraryPath` / `addLibrary` / `addFile` | `tcc_add_library_path` / `tcc_add_library` / `tcc_add_file` |
| `defineSymbol` / `undefineSymbol` | `tcc_define_symbol` / `tcc_undefine_symbol` |
| `addSymbol` | `tcc_add_symbol` |
| `setErrorHandler` / `setIO` | `tcc_set_error_func` |
| `TinyC.runCli(io, ...)` | `tinyc_main_io`（io 经 `tcc_io_callback` 组成 TCCIO） |
| `TinyC.runCli(...)` | `tinyc_main` |
| `compileString` | `tcc_compile_string` |
| `compileFile` | `tcc_add_file`（libtcc.h 没有 `tcc_compile_file`） |
| `setOutputType` | `tcc_set_output_type`（常量 `TinyC.TCC_OUTPUT_*`） |
| `outputFile` | `tcc_output_file` |
| `run` | `tcc_run`（目标程序在宿主进程内运行，其 exit 与崩溃归宿主） |
| `runMode` | `tcc_run_mode`（带模式参数运行，返回 `RunStatus`） |
| `TccImage.load` / `loadMemory` / `run` / `symbol` / `close` | `tinyc_image_load_file` / `tinyc_image_load_memory` / `tinyc_image_run` / `tinyc_image_symbol` / `tinyc_image_free` |
| `relocate` / `getSymbol` | `tcc_relocate` / `tcc_get_symbol` |

## 运行程序与装载映像

`TccSession.runMode(mode, args...)` 带模式运行已编译程序的
`main`，返回 `RunStatus`——`kind` 为 `"exited"` 时带
`exitCode`，为 `"signaled"` 时带 `signal`。模式 `"in-process"`
即 `run`：程序与本进程共享地址空间，崩溃与宿主同归于尽。模式
`"subprocess"` 在子进程中运行程序并报告其终止方式，宿主存活。
两种模式都不是安全沙箱：子进程与本进程同凭据。

`TccImage` 用用户态装载器装入可执行映像（ELF 宿主上是 ELF，
Windows 上是 PE）：映像由装载器自己映射、重定位、绑定后运行，
不经系统装载器、不从磁盘执行文件。只支持位置无关映像；映像
旁边的依赖由装载器递归装入，其余依赖取自宿主进程。
`TccImage.load(path)` / `loadMemory(bytes, name)` 装入，
`run(mode, args...)` 以同样两种模式运行，`symbol(name)` 返回
导出符号的地址。

## 宿主符号

`TccSession.addSymbol(name, segment)` 注册一个宿主地址——Java
方法的 Panama upcall stub，或一段数据段——编译产物可按名字调用
或引用。作用域：注册的是本进程的地址，只在进程内运行成立
（MEMORY 输出 relocate 之后，经 `run` 或取符号调用）。文件输出
不支持：会话注册过宿主符号后，它的 `outputFile` 直接报错，不会
产出把本进程地址写死的文件。segment 的生命周期必须长于会话。

## IO

`TccIO` 是三个通道的接口：`writeOut`、`writeErr`、`readIn`，数据以字节传递。
现成实现：`TccIO.stdio()`（System 流）、`TccIO.of(out, err, in)`（流适配，
null 回落 System 流）、`TccIO.capturing()`（内存攒积，out/err 分开取）。

当前接入状态：

- 错误通道：`TccSession.setIO(io)` 或 `setErrorHandler(handler)` 后，
  libtcc 的错误文本经 Panama upcall 跳板以字节交给 `writeErr`。
- 会话 IO：`TccSession.setIO(io)` 还把三通道组成回调型 TCCIO，经
  内核 `tcc_set_io` 装到本会话自己的 state 上；本会话的预处理输出
  与它运行的目标程序 stdio 走该 IO，与其它会话互不影响。
- 全部三通道：`TinyC.runCli(io, args...)` 把 `writeOut` / `writeErr` /
  `readIn` 的跳板经内核 `tcc_io_callback` 组成回调型 TCCIO，传给
  `tinyc_main_io`，装在该次 main 所建的 state 上：编译器自身的
  输出（版本、预处理结果等）走 `writeOut`、诊断走 `writeErr`、
  `readIn` 随 TCCIO 一并传给内核。不带 io 的 `runCli(args...)` 走
  `tinyc_main`，输出走进程真实 stdio，与命令行一致。
- 跳板遵守四条规矩：异常不穿 C 边界（抓住存下、原生调用返回后以
  `TccException` 重抛）；字节传递不假设 `\0` 结尾；stub 所在 Arena
  钉到调用结束（会话错误回调钉到 `close()`）；回调在调用线程同步执行。
- 默认不设任何回调：libtcc 的报错走进程真实 stderr，与命令行一致。
- 带 IO 跑 `-run` 时，目标程序在运行期间的 stdin 由 `readIn` 喂入、stdout 与 stderr 分别经 `writeOut` 与 `writeErr` 交付；不带 IO 时目标程序用进程真实 stdio。

## SIMD 内建函数

自带头文件集包含每个目标的 SIMD 内建头，位于 sysroot 的
`lib/tcc/include/`——编译器的默认头文件搜索路径，不需要另外
安装，也不需要加 `-I`：

- AArch64 目标：`#include <arm_neon.h>`——ACLE NEON 表面；
  点积家族需 `-march=armv8.2-a+dotprod` 或更高基线。
- x86-64 目标：`#include <immintrin.h>`——SSE、SSE2、SSSE3、
  SSE4、AVX、AVX2、FMA、F16C 与 AVX-512 子集，由 `-march`
  门控（`x86-64-v3` 为 AVX2 级别，`x86-64-v4` 为 AVX-512）。
- riscv64 目标：`#include <riscv_vector.h>`——RVV 1.0 API 的
  定长形式；要求 `-march` 带 V 扩展，如 `rv64gcv_zvl256b`。

每个头具体有哪些指令、哪些扩展不提供，见根 README 的
「SIMD 内建函数」一节。

## 构建与测试

```sh
bash build.sh        # 产出 dist/tinyc.jar，并编好测试类
bash run-tests.sh    # 三遍：A 系统属性直指本地文件 / B Jar 解压分发模式 / C 宿主模拟
```

宿主模拟（C）由本包清单驱动：模拟的组合在包内则解析并跑全套，不在则
断言错误指名该宿主并列出包内全部组合；32 位宿主单独断言拒绝。

`build.sh` 与 `run-tests.sh` 用同一套规则定位 JDK：按候选逐个核验
主版本号，取第一个 ≥ 22 的，保证编译与运行出自同一个 JDK。
