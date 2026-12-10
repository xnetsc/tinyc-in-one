# TinyC 安卓包（AAR）

[English](README.md) | **简体中文**

把 TCC 编译器以 AAR 形式带进 Android 应用：应用在进程内调
`com.tinyc.Tinyc` 就能编译 C 代码，也能以命令行语义一次性运行
（`Tinyc.runCli`）。原生侧是双形态文件的安卓变体 `libtinyc.so`
（libtcc 内核 + JNI 入口），目标 triple 与 ABI 对应：
arm64-v8a → `aarch64-linux-android`，x86_64 → `x86_64-linux-android`，
host 与 target 同为安卓，sysroot 用 bionic 的头与库。

## 集成

Gradle（app 模块）：

```gradle
dependencies {
    implementation files('libs/tinyc-android-release.aar')
}
```

AAR 只带 arm64-v8a 与 x86_64 两个 ABI；应用的 minSdk 需不低于 24。

初始化（Application 或首个使用点调一次）：

```java
TinycAssets.Paths paths = TinycAssets.init(context);
```

`init` 做两件事：把当前 ABI 对应 triple 的 toolchain 与 sysroot 从
assets 解压到 `filesDir/tinyc/<version>/<triple>/`（assets 不是真实
文件，TCC 读不了，必须先落地；已解压过会按标记直接复用），并记录
`libtinyc.so` 的真实路径供 `runCli` 填 `argv[0]`。

AAR 只自带设备 ABI 自身目标：assets 里是它的 toolchain 与
sysroot，jniLibs 里是它的 `libtinyc-<target>.so`。其余每个目标都
是一对可下载组件——编译器组件（该目标的 `.so`）与 sysroot 组件
——列在 AAR assets 里的 `packaging-manifest.json` 中并带 sha256
哈希。对交叉目标调用 `TinycAssets.init(context, target)` 时，第一
次使用自动下载这两个组件、按清单校验哈希、解压进
`filesDir/tinyc-components/`，再把 sysroot 映射成与自带目标相同
的 toolchain/sysroot 形状。平坦目标的服务镜像是它自己的一个独
立组件，不在 sysroot 组件里：只在编出的程序真正引用服务面时才
下载，时点就是链接把它放到产物旁边、形成部署单元的那一刻。
组件的规范源是对应 GitHub Release 的
附件；部署可用 `TINYC_COMPONENT_BASE_URL` 设置（Android 上是系统
属性 `tinyc.component.base.url`）把本库指向镜像源。

## 用法

会话式 API（与 libtcc 的 `tcc_*` 一一对应）：

```java
try (Tinyc t = Tinyc.create(paths)) {
    t.setOutputType(Tinyc.OUTPUT_OBJ);
    t.addIncludePath("/data/user/0/com.example/files/mylib/include");
    t.compileString("int answer(void) { return 42; }");
    t.outputFile(new File(dir, "answer.o").getAbsolutePath());
}
```

命令行语义（对应双形态文件的 `tinyc_main` 入口，返回退出码，
全进程串行）：

```java
int rc = Tinyc.runCli("-o", outPath, "-I", includeDir, sourcePath);
```

IO（默认直达真实 stdio；可按通道换成流或回调，回调收到的是原始
字节块）：

```java
TinycIO io = TinycIO.of(byteArrayOutputStream, byteArrayOutputStream, null);
t.setIO(io);              // 会话式
Tinyc.runCli(io, "-E", sourcePath);   // 命令行式
```

动态添加头与库就是运行时给本地真实路径，不拷贝、不打包：目录走
`addIncludePath` / `addLibraryPath`，单个库文件走 `addFile`，单个头
文件把其父目录加进 `addIncludePath`。路径指应用沙盒内可读的真实
文件。用户路径排在内置 sysroot 之前，同名头以用户版本为准：
`Tinyc.create(paths)` 绑定的 sysroot 路径在第一次编译动作前才注册，
此前加的用户路径天然在前。

宿主函数：`addSymbol(name, signature, fn)` 把一个 Java 方法注册
成编译产物可按名字直接调用的宿主函数（`tcc_add_symbol`）。签名
是 `<ret>(<params>)`，类型字母 i（int）、l（long）、d（double），
ret 另可为 v（void）；参数至多 3 个——超出此支持面直接抛异常，
不静默错位。参数以装箱形式（Integer / Long / Double）进
`fn.invoke(...)`，返回装箱后的结果。JNI 层经一张固定跳板表桥接：
全进程所有会话合计 16 个槽位（`Tinyc.MAX_HOST_SYMBOLS`）。作用
域：注册的是本进程的地址，只在进程内运行成立（MEMORY 输出，经
`run(...)`）。文件输出不支持：注册过宿主符号后，`outputFile`
直接报错，不会产出把本进程地址写死的文件。

注意事项：

- `Tinyc.run(...)` 与 `runCli` 里的 `-run` 是把编译出的代码在本
  进程内运行，目标程序的 exit 与崩溃归宿主应用。
- `Tinyc.runMode(mode, programName, progArgs...)` 带模式运行已
  编译程序，返回 `RunStatus`——`kind` 为 `"exited"` 时带
  `exitCode`，为 `"signaled"` 时带 `signal`。模式 `"in-process"`
  即 `run`。模式 `"subprocess"` 在编译与重定位完成后 fork：子
  进程跳入程序入口，父进程报告其真实终止状态，应用进程存活。
  两种模式都不是安全沙箱：子进程与应用同 UID 同权限。
- `TinycImage` 用用户态装载器装入可执行 ELF 映像
  （`TinycImage.load(path)` / `loadMemory(bytes, name)`）：映像
  由装载器自己映射、重定位、绑定后运行，不经系统装载器、不从
  磁盘执行文件——正是绕开 targetSdk 29+ 落盘可执行文件禁执的
  形态。只支持位置无关映像（ET_DYN）；映像旁边的依赖由装载器
  递归装入，其余依赖取自运行它的进程。`image.run(mode, args...)`
  以同样两种模式运行；`image.symbol(name)` 返回导出符号在本
  进程里的地址。对映像而言，模式 `"subprocess"` 在独立进程里
  运行：AAR 声明了一个私有 runner 服务
  （`android:process=":tinyc_runner"`，与应用同 UID 同权限——
  崩溃/退出隔离，不是安全沙箱），它在自己的进程里装入同一映像
  并运行，本进程只收到真实终止状态（退出码或信号）。交接走
  应用私有目录里的文件（映像与一份写明目标、映像路径与 argv
  的请求文件），Binder 只传交接目录路径与打包后的状态。该
  模式需要 Context：先调一次 `TinycAssets.init(context)`
  （它注册 application Context）或
  `TinycRunnerClient.install(context)`；未注册时指名报错，
  不会静默改在本进程里跑。文件装入的映像由 runner 进程在运行
  时按路径装入，路径须在运行返回前保持有效；内存装入的映像
  字节由 `TinycImage` 留存，经交接文件送过去。
- 单个 `Tinyc` 实例不是线程安全的，不要跨线程共用；`runCli` 内部
  已串行。
- IO 回调在发起编译的线程上同步执行；回调抛出的异常由 JNI 层存下，
  原生调用返回后在 Java 侧原样抛出，不穿过 C 栈。

## 包内结构

```
src/main/
├─ java/com/tinyc/
│  ├─ Tinyc.java          会话式 API + runCli
│  ├─ TinycNative.java    JNI 声明（包内私有）
│  ├─ TinycIO.java        IO 接口与流适配
│  ├─ TinycAssets.java    assets 解压初始化（依赖 android.*）
│  ├─ TinycComponents.java  交叉目标组件的获取、校验、缓存与 sysroot 映射（纯逻辑）
│  ├─ TinycImage.java     用户态装载器映像 API
│  ├─ RunStatus.java      带模式运行的终止状态（纯逻辑）
│  ├─ TinycRunner.java    映像 runner 交接：Bridge 注册表与请求文件 codec（纯逻辑）
│  ├─ TinycRunnerClient.java  绑定 runner 服务并交接运行（依赖 android.*）
│  ├─ TinycRunnerService.java android:process runner 组件（依赖 android.*）
│  ├─ TinycArgs.java      argv 组装（纯逻辑）
│  └─ TinycException.java
├─ jni/
│  ├─ tinyc_jni.c         JNI 胶水：转发 tcc_* / tinyc_main，IO 回调与宿主符号跳板
│  ├─ tinyc_kernel_adapter.c  内核适配层，与 JNI 胶水一同编入 libtinyc.so
│  ├─ tinyc_kernel.h      内核新增声明（TCCIO、tinyc_main）
│  ├─ CMakeLists.txt      内核构建把 JNI 胶水编入 libtinyc.so 时用
│  └─ Android.mk          同上的 ndk-build 版
├─ jniLibs/<abi>/         该 ABI 自身目标的 libtinyc-<target>.so（arm64-v8a、x86_64），由 native-libs 构建放入
└─ assets/
   ├─ packaging-manifest.json  组件索引（只有 components 节）
   ├─ toolchain/<triple>/   仅两个安卓目标：TCC 自带头、libtcc1.a 与 runmain.o
   └─ sysroot/<triple>/     仅两个安卓目标：bionic 系统头与库的目录（include/、lib/）
```

## SIMD 内建函数

自带头文件集包含两个安卓目标的 SIMD 内建头，位于 sysroot 的
`lib/tcc/include/`——编译器的默认头文件搜索路径，不需要另外
安装，也不需要加 `-I`：

- `aarch64-linux-android`：`#include <arm_neon.h>`——ACLE
  NEON 表面；点积家族需 `-march=armv8.2-a+dotprod` 或更高
  基线。
- `x86_64-linux-android`：`#include <immintrin.h>`——SSE 到
  AVX-512 子集，由 `-march` 门控（`x86-64-v3` 为 AVX2 级别，
  `x86-64-v4` 为 AVX-512）。

每个头具体有哪些指令、哪些扩展不提供，见根 README 的
「SIMD 内建函数」一节。

## 构建

`jniLibs` 里的 `libtinyc.so` 与 `assets/toolchain` 的实际内容是构建
产物：源码树里只有目录布局，由 `native-libs` 模式用 NDK 生成
（内核 unity 构建 + JNI 胶水，每个 ABI 一个 .so；同时把 TCC 自带头、
libtcc1.a 与 runmain.o staged 进 toolchain assets；toolchain assets
由占位变为实际内容时，它会递增 `TinycAssets.ASSETS_VERSION`，
设备端据此弃用旧解压目录）。组装 AAR 前先跑一次：

```sh
./build.sh native-libs   # 需要 NDK（NDK_HOME / ANDROID_NDK_HOME）
./build.sh               # = gradle assembleRelease，产物在 build/outputs/aar/
```

Gradle 构建配置：JDK 17、Android SDK platform 35、AGP 8.6.1。

辅助校验（不需要设备）：

```sh
./build.sh jvm-test   # 对 android.jar 编译全部 Java 源码、跑 JVM 纯逻辑
                      # 测试、javac -h 生成 JNI 头并核对胶水实现、
                      # 有 NDK 时对 arm64-v8a 与 x86_64 各做一次 JNI 胶水
                      # 编译检查；输出留档到 test-output.txt
./build.sh manual-aar # 用 javac + aapt2 + zip 按 AAR 布局组装 .aar，
                      # 产物路径与 Gradle 构建相同
```

设备侧测试在 `src/androidTest/`（`connectedAndroidTest`），需要真机
或模拟器；`consumer-test/` 是一个独立的消费者应用模块，它的设备测试
以最终用户的方式集成 AAR 并调用公开 API。
