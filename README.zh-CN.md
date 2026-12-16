# tinyc-embedded

[English](README.md) | **简体中文**

把 TinyC（TCC 0.9.28rc）做成可嵌入的编译器来分发：编译器本体加上它
的头文件与库文件，按目标产出一份双形态原生文件，并为 Node.js、
Python、Java、安卓与浏览器各做一个生态包。

## 双形态文件

`build/dist/x86_64-linux-gnu/bin/tinyc` 是同一个文件，同时是：

- 可执行文件——直接运行，行为与 `tcc` 命令一致；
- 动态库——`dlopen` 它，调 libtcc 的 `tcc_*` API，或调导出的
  `tinyc_main(argc, argv)` / `tinyc_main_io(argc, argv, io)` 在宿主
  进程内获得命令行语义。调 `tinyc_main` 返回退出码，不结束宿主
  进程。

构建方式（见 `build.sh`、`patches/apply_patches.py`）：

- `tcc.c`（包含 `libtcc.c` 的单体构建）以 `-fPIC` 编译、
  `-pie -Wl,--export-dynamic` 链接，其 `main` 改名为导出的
  `tinyc_main`，再由一个薄的真 `main` 转发给它。
- glibc 拒绝 dlopen 带 `DF_1_PIE` 标志的可执行文件，链接后用
  `tools/clear_pie_flag.py` 清掉该位；执行不受影响，清完的文件
  即可被 dlopen。
- `-dumpmachine` / `-dumpversion` 改为在 state 上置一个标志，不再
  调 `exit(0)`；`tinyc_main` 检查该标志并返回 0。

同一思路在各平台取该平台允许的形态：

- **Linux**——就是上面的 PIE 文件，可执行且可直接 dlopen。
- **Windows**——带导出表的 EXE。`LoadLibrary` 可以加载它；宿主
  胶水随后调一次导出的 `tinyc_init()`，再用 `tinyc_main` /
  `tcc_*`。
- **macOS**——PIE 可执行文件不能被 dlopen（Mach-O 的 `MH_PIE` 与
  `MH_DYLIB` 互斥），因此文件内预置一份 dylib 段，由包的胶水层
  解到缓存目录再 dlopen。对使用者仍是一个发行文件。

## 两种入口

每个包在同一份文件上提供相同的两种入口：

- **命令行式**——传参数数组，拿退出码。胶水把 `argv[0]` 填成原生
  文件自身的路径，使编译器能找到它自带的头与库。`tinyc_main`
  持有进程级全局状态：调用由胶水串行化，不可并发、不可重入。
- **会话式**——持有一个状态对象（封装 `tcc_new` / `TCCState`），
  逐步驱动 `tcc_*` API：加路径、编译字符串或文件、产出目标文件，
  或重定位进内存后直接调用编译出的函数。

## IO

编译器自身的输出走 `TCCIO` 接口（`core/tinyc_io.h`）：
`write_out` / `write_err` / `read_in` / `flush` 加一个上下文指针。
IO 按 TCCState 逐个安装（`tcc_set_io`），没有进程级当前 IO；
未装 IO 的 state 用默认实现，直接写进程的真实 stdio。现成实现：
`tcc_io_stdio`、`tcc_io_buffer`（分开或合并两种存法）、`tcc_io_file`、
`tcc_io_fd`、`tcc_io_FILE`、`tcc_io_callback`、`tcc_io_null`、
`tcc_io_tee`。编译器的报错、帮助、版本、搜索路径输出与 `-E`
预处理输出都经所属 state 的 IO；宿主进程的 fd 0/1/2 从不被替换。
编译出的程序在进程内运行期间（见下面的 run 规则），它的
stdin/stdout/stderr 在该次运行内接到运行中 state 的 IO 上。
各包还可以传入自己的回调、流或文件对象，见各包小节。

## 宿主与目标

**宿主**是 TCC 自己运行的平台，**目标**是它编译产出的平台。一份
二进制只服务一个目标；一个包只自带与自己同宿主、同目标的那一
个组合——该目标的二进制与它的 sysroot；其余每个目标都是一对可
下载组件（编译器组件与 sysroot 组件），第一次用到该目标时由包
自动获取、按随包清单里的 sha256 哈希校验、按用户缓存在本地。
平坦目标的服务镜像是它自己的一个独立组件——不在它的 sysroot
组件里——只在编出的程序真正引用服务面时才获取，时点就是链接
把镜像放到产物旁边、形成部署单元的那一刻；从不引用服务面的
程序永远不会下载它。
宿主与目标都只提供 64 位——32 位宿主上，各包加载器直接
报该宿主不受支持，不回退到其它平台的文件。

宿主：

| 宿主 triple | 形态 |
|---|---|
| `x86_64-linux-gnu` | 原生包（glibc） |
| `aarch64-linux-gnu` | 原生包（glibc） |
| `x86_64-w64-mingw32` | 原生包（Windows x86-64） |
| `arm64-apple-darwin` | 原生包（macOS） |
| `x86_64-apple-darwin` | 原生包（macOS） |
| `aarch64-linux-android`、`x86_64-linux-android` | 安卓 AAR；宿主与目标同为设备本身 |

目标共 12 个：`x86_64-linux-gnu`、`aarch64-linux-gnu`、
`riscv64-linux-gnu`、`x86_64-w64-mingw32`、`aarch64-linux-android`、
`x86_64-linux-android`、`arm64-apple-darwin`、`x86_64-apple-darwin`、
`wasm32-wasi`、`x86_64-none`、`aarch64-none`、`riscv64-none`。
每个目标能产出的输出格式（ELF / PE / Mach-O / WebAssembly /
平坦二进制镜像及文件扩展名）记录在该目标 `manifest.json` 的
`outputs` 字段里，在所有包里一致。

三个 `-none` 目标是纯 CPU 目标：没有操作系统、没有 libc、没有
crt。产物是平坦二进制镜像，首字节即入口，基址定死、重定位全部
解完。其 sysroot 带 freestanding 头文件、编译器运行时
（`libtcc1.a`）、启动垫片（`flatstart.o`）与平台库
（`libtinycplat.a`：机器控制、中断与异常、定时器、串口、虚拟化、
安全监视器面与 PCIe，全部以 C 函数与回调接口提供）。

- `riscv64-linux-gnu` 只是编译目标，没有 riscv64 宿主包。
- iOS 没有原生包：代码签名与禁止执行运行时生成代码这两条，使
  运行时下发的原生二进制在 iOS 上没有成立路径。iOS 上用浏览器包。

**run 规则。** 编译成文件对所有（宿主，目标）组合都成立。把编译
出的程序在宿主进程内运行（`tcc_run`、`-run`）只在目标就是宿主
自身平台时成立；交叉组合在调用点直接报错并指明该组合。浏览器是
同一条规则、宿主换成浏览器本身：只有 `wasm32-wasi` 的产物能在
浏览器里跑。注意进程内运行是把编译出的程序放进你自己的进程里
执行——它的 `exit()` 与崩溃都落到宿主头上。

**运行模式与映像装载器。** `tcc_run_mode` 给运行加了模式参数：
进程内（即 `tcc_run` 的语义）或子进程——程序在子进程中运行，
父进程报告其终止方式（退出码或杀死它的信号），宿主存活。
Windows 上注册过宿主符号的会话走子进程模式时用镜像转移：宿主
程序带自己原来的命令行被重新拉起（握手经环境变量传递），已重
定位映像经共享内存交过去，子进程加载本库时接管执行。
`tinyc_image_*` 装载器自己装入一个可执行文件（ELF 宿主上是
ELF，Windows 上是 PE）——段、重定位、导入、初始化段全由它
做——并以同样两种模式运行，不经系统装载器、不从磁盘执行
文件；只支持位置无关映像。五个包面都暴露这两组接口。两种模式
都不是安全沙箱：子进程与宿主同凭据。装载器的两条限制是明说的、
不静默：guest 的 TLS 不支持（手动装载的模块没有在系统动态链接
器里注册，没有 TLS 块可分配——需要 TLS 的 ELF 映像在装载时以
点名 TLS 重定位的错误拒收；PE 映像会跑 TLS 回调，但装载器不
分配 TLS 存储）；进程内运行是串行的——同一进程不得同时进程内
运行两个映像，子进程运行无此限制。

## 随包库

每个目标的 sysroot 都随包五个 C 库，用普通的 `-l` 拼写链接，
不依赖机器上装有任何东西——原生 sysroot 里是静态归档，
wasm32 sysroot 里是 side 模块：

- `-lcurl` —— libcurl 8.11.1：HTTP/HTTPS/WebSocket，TLS 走
  mbedTLS。
- `-lpcre2` —— PCRE2 10.45：正则表达式（8 位、无 JIT）。
- `-lmbedtls`、`-lmbedx509`、`-lmbedcrypto` —— mbedTLS
  3.6.2：TLS 客户端与服务端、X.509、密码学。
- `-lpqc` —— 后量子密码：经 `<psa/crypto.h>` 的 PSA Crypto
  API 提供 ML-KEM（FIPS 203，512/768/1024 三档）与 ML-DSA
  （FIPS 204，44/65/87 三档）。key type、算法标识与入口都是
  PSA 的——ML-KEM 用 `psa_encapsulate()` /
  `psa_decapsulate()`，ML-DSA 用 `psa_sign_message()` /
  `psa_verify_message()` 及其 `_with_context` 形式——密钥对
  按 PSA 格式导入导出（ML-KEM 的种子对、ML-DSA 的种子）。
  `-lpqc` 与 `-lmbedcrypto` 的通用 PSA 入口是同一套 API 的
  两个提供者、密钥store 互不相通：程序的 ML-KEM 与 ML-DSA
  密钥由 `-lpqc` 管理。
- `-ltinycoro`：ucontext 协程面，即 `<ucontext.h>` 的
  `getcontext`、`setcontext`、`makecontext`、`swapcontext`，
  每个目标同一接口。目标 C 库自带这四个函数的（Linux 与
  macOS 目标），程序用的就是它自带的实现；不自带的
  （Android、Windows），用随包实现，该实现在这两个目标上
  同时进 `libtcc1.a`，程序用 `<ucontext.h>` 时不带任何
  标志即可链接。wasm32 的实现跑在运行时的 JSPI 挂起之上，
  需要带 `WebAssembly.promising` 的引擎；没有 JSPI 的引擎
  上第一次切换给点名错误。支持的用法是 `makecontext` 加
  `swapcontext`，以 `uc_link` 衔接；`getcontext` 的捕获不
  是 setjmp 式重入点（见 `<ucontext.h>`）。

## 动态添加自己的头文件与库

包内集合之外的头与库在使用时给出——本地的以真实文件系统路径
给出、原样使用，不拷贝、不打包：

- 目录走命令行 `-I` / `-L`，或 API 的 `tcc_add_include_path` /
  `tcc_add_library_path`；
- 单个头文件注册其父目录；
- 单个库文件走 `tcc_add_file`。

以上每一处也可以直接给 `http://` 或 `https://` 的 URL。URL
目录按名在其下解析——`-I` 解析头文件、`-L` 配合 `-l` 解析库，
搜索顺序与本地目录相同。URL 文件先抓取下来，再与本地文件完全
同等对待。一次编译需要的资源在编译开始前按 include 闭包预先
抓齐，编译过程本身不等网络；抓取由编译器本体完成，用的是自带
的 libcurl 与 TLS 栈，不依赖机器上装有 curl。抓取结果缓存在
磁盘上——设了 `$TINYC_URL_CACHE` 用它，否则用平台缓存目录
（`$XDG_CACHE_HOME` 或 `~/.cache`）下的 `tinyc/url`——缓存里
已有的资源不再重复下载。服务器回答 404 的名字在缓存里记一天、
跨进程有效，重复编译不再重复探测。闭包抓取有两条限制：宏展开
算出的 include 名无法在编译前枚举，这类头只在本地目录里解析、
找不到时报通常的找不到文件错误；作为另一个包的一部分抓回的
zip 包不再往下解开——包只在添加面入口一层被识别。

抓回的资源只有两种形态——单个文件或 zip 包，由内容字节判定、
不看 URL 后缀。zip 包先解开再按内容形态参与：包目录进入头与
库的搜索路径，包内源文件按包内顺序一起参与编译；载荷是程序
的包在 `-run` / `tcc_run` 时就运行该程序，它需要的库在包内
解析。

用户路径注册在包内 sysroot 之前，同名时以用户版本为准。每次编译
都组装一个新的 state，路径清单改动后下一次编译即生效，不用重启
进程。（浏览器包没有可指向的真实文件系统，文件以内容进入它的
虚拟文件系统，见其小节。）

## SIMD 内建函数

SIMD 内建头文件是编译器自带头文件集的一部分：在每个包、每个
目标的 sysroot 里都位于 `lib/tcc/include/`，即编译器的默认头
文件搜索路径。不需要另外下载，也不需要加 `-I`；用哪个头只取
决于编译的目标。

这些头里的每个内建名都是宏，展开为发射真实指令的编译器内建
（本编译器没有内联器，函数形态会变成每次操作一次调用）。收录
规则只有一条：目标硬件有这条指令才提供——不把宽操作拆成窄操
作模拟，也不拿标量代码冒充。

### AArch64 —— `arm_neon.h`

目标：`aarch64-linux-gnu`、`aarch64-linux-android`、
`arm64-apple-darwin`。

```c
#include <arm_neon.h>
```

ACLE NEON 表面，共 3356 个内建，覆盖标准向量类型
（`int8x16_t`、`float32x4_t` 等）上的加载存储（普通、按
lane、交错）、算术、逻辑、比较、移位、乘加、宽化与窄化、转
换、lane 提取/插入与复制、查表、归约。NEON 是 AArch64 的基
线组成部分，默认 `-march` 即可用。点积家族（`vdotq_s32`、
`vusdotq_u8` 等）另需 DOTPROD，用 `-march=armv8.2-a+dotprod`
或更高的基线开启；未开启时用它会在编译期报错并点名缺失的
特性。

不提供（属独立可选扩展、不在本表面内）：FP16 与 BF16 算术、
加密扩展（AES、SHA1、SHA256、PMULL）、i8mm 矩阵乘、FCMA
复数运算、多寄存器查表形式。

### x86-64 —— `immintrin.h`

目标：`x86_64-linux-gnu`、`x86_64-w64-mingw32`、
`x86_64-linux-android`、`x86_64-apple-darwin`。

```c
#include <immintrin.h>
```

`immintrin.h` 包含下表全部按扩展分的头，每个分头也可单独
include。共 4241 个内建。

| 头文件 | 扩展 |
|---|---|
| `xmmintrin.h` | SSE |
| `emmintrin.h` | SSE2 |
| `tmmintrin.h` | SSSE3 |
| `smmintrin.h` | SSE4.1、SSE4.2 |
| `avxintrin.h` | AVX |
| `avx2intrin.h` | AVX2 |
| `fmaintrin.h` | FMA |
| `f16cintrin.h` | F16C |
| `avx512fintrin.h` | AVX-512F |
| `avx512bwintrin.h` | AVX-512BW |
| `avx512cdintrin.h` | AVX-512CD |
| `avx512dqintrin.h` | AVX-512DQ |
| `avx512vlintrin.h` | AVX-512VL |
| `avx512vbmiintrin.h` | AVX-512VBMI |
| `avx512vnniintrin.h` | AVX-512VNNI |

哪些头可用取决于目标特性等级，由 `-march` 设定、由预定义宏
（`__SSE2__`、`__AVX2__`、`__AVX512F__` 等）反映：默认基线开
SSE 与 SSE2；`-march=x86-64-v3` 增加 SSSE3、SSE4.1/4.2、AVX、
AVX2、FMA、F16C；`-march=x86-64-v4` 增加上表 AVX-512 子集。
用了未开启扩展的内建会在编译期报错。

不提供：MMX、AVX512BF16、AES-NI / PCLMUL / SHA，以及
AVX512FP16、AVX-VNNI、AMX 等后续扩展——不在表里的扩展，其
内建就不在头里。

### RISC-V —— `riscv_vector.h`

目标：`riscv64-linux-gnu`。

```c
#include <riscv_vector.h>
```

RVV 1.0 内建 API 的定长形式，共 12237 个内建。此头要求
`-march` 带 V 扩展，
如 `-march=rv64gcv_zvl256b`。向量类型是定长的，大小由目标的
最小向量长度决定（`__riscv_v_min_vlen`，来自 `-march` 的
`zvl<N>b` 分量；未给 `zvl` 时为 128）；标准 API 的 `vl` 参数
就是类型的 lane 数——每个操作恒覆盖整个类型。表面覆盖完整
的类型/LMUL 矩阵（mf8 到 m8，整数与浮点）：单位步长、跨步与
索引加载存储，算术与逻辑，乘加，宽化与窄化，浮点运算与转
换，归约，滑移与聚集，掩码操作。标准 API 的变长编程模型
（运行时设长度的多态类型）不提供；这里是同一套 API 的定长
形式。

### WebAssembly —— `wasm_simd128.h`

目标：`wasm32-wasi`（浏览器包）。

```c
#include <wasm_simd128.h>
```

WebAssembly SIMD128 内建集，基于 `v128_t`。同一 sysroot 还
带 wasm 形态的 `arm_neon.h`、`xmmintrin.h`、`emmintrin.h`：
NEON 与 SSE/SSE2 表面中映射到 v128 操作的子集。这四个头在
浏览器包里只随 `wasm32-wasi` 的 sysroot 出货；上面的原生
形态头随原生包出货。

### guest 栈尺寸

每个目标都可在链接时指定栈尺寸：`-Wl,-stack=<字节数>`、
`-Wl,-stack-size=<字节数>` 或 `-Wl,-z,stack-size=<字节数>`。
取值为字节数，须为 16 的正倍数、至多 1 GiB（1073741824），
其它值报错。所有目标的默认值都是 1 MiB（1048576）。尺寸
落在何处取决于目标的格式：

- ELF（linux-gnu 与 linux-android 目标）：PT_GNU_STACK
  程序头的 p_memsz。
- PE（`x86_64-w64-mingw32`）：可选头的 SizeOfStackReserve。
- Mach-O（apple-darwin 目标）：LC_MAIN 加载命令的
  stacksize。
- `wasm32-wasi`：模块布局中的栈跨度；dylink 模块还会记进
  元数据，装载器按它分配该模块的每线程栈区。

记录下的尺寸在运行时管什么由各平台自身决定：wasm 装载器
与 Windows 装载器按它定栈尺寸；Linux/glibc 的线程栈尺寸
由 RLIMIT_STACK 治理，PT_GNU_STACK 的值是需求的标准声明
位。

## 内联汇编

两个面共存。GCC 扩展 asm 面（`asm ("..." : 输出 : 输入 :
clobbers)`，AT&T 语法）原样不变。其旁是微软风格面：裸汇
编文本、无引号、无操作数替换，用目标自家汇编器的语法
（x86_64 上是 Intel 语法）：

```c
int y = x;
__asm {
    mov eax, y
    add eax, 5
    mov y, eax
}
__asm inc y
```

`__asm { ... }` 块内一行一条指令；`__asm` 后跟单条指令是
单行形态。构造内 `;` 起注释、到行尾止。块内定义的标签可
从同一块以及本函数内后续的块跳回。某个 `__asm` 属于哪个
面，由关键字后跟什么决定：`(`、字符串或 `volatile`/`goto`
限定词走 GCC 面；`{` 或指令走微软风格面。两个面互不消费
对方的输入，为一种语法写的文本在另一种里是报错，绝不静
默换一种解释。

在 `x86_64` 目标上，操作数模型是内存直达：裸 C 变量名即
该变量的内存操作数——局部变量与参数是其栈槽，全局是其符
号（按 x64 惯例编码为 RIP 相对）。默认操作数尺寸由变量
的 C 类型定；`BYTE`/`WORD`/`DWORD`/`QWORD PTR` 限定覆盖
之；取地址用 `lea`。数字按 C 字面量写（`0x…`、十进制、
字符常量）。未定义的名字是点名报错。

本面的寄存器约定：`rax`、`rcx`、`rdx` 与 `r8`–`r11` 随便
改；块写到非易失寄存器（`rbx`、`rbp`、`rsi`、`rdi`、
`r12`–`r15`）时，由编译器在块前后保存/恢复，块内永远不
必自己做。

在 `aarch64` 与 `riscv64` 目标上，同一个面把块逐条喂给
目标自家汇编器，但操作数模型是寄存器快照——这两家的指
令集没有内存操作数：块前把块里点名的每个 C 变量装入分
配到的寄存器，文本中的名字换成该寄存器；块后把每个快照
写回变量的家。数组名与结构体名代表其地址，同样装入、永
不写回。地址语境中的名字——分支与调用目标、地址指令的
符号操作数——保持符号形态，由汇编器自己解析。编译器先
扫块内文本自己用到的寄存器名，快照绝不分配到这些寄存器
上；快照优先用被调用者保存寄存器，块碰到的任何被调用者
保存寄存器（点名用到的与被分配的）都由编译器在块前后保
存/恢复。快照机制自己赖以工作的寄存器——两家的 `sp`、
aarch64 的 `x29`、riscv64 的 `s0`——不得作块内指令的目
的操作数。

名字被看作多宽由其 C 类型定：aarch64 上 8 字节变量看作
`x` 寄存器、其余整数看作 `w` 寄存器、`double` 看作 `d`、
`float` 看作 `s`；riscv64 上整数与指针变量按整寄存器宽
度看、`double` 在 `f` 寄存器里看作 `.d`、`float` 看作
`.s`。块内有调用时不得点名浮点变量：两家都没有能活过
调用的浮点寄存器，报错会点名说明。volatile 与线程局部
变量没有快照形态，点名拒绝。

快照模型的别名规则，明说：块的存续期间，快照即该变量。
块内经指针的写、或块所调用函数的写，改的是变量的内存、
不是其快照；块末的写回会用快照的值覆盖那块内存。块必须
观测到这类写时，须改经一个快照变量传值。

两家目标汇编器已实现的子集划定文本能写什么，此面与 GCC
面同理：aarch64 汇编器只实现整数子集——没有浮点与 SIMD
指令（浮点快照只能穿块携带、不能被计算）、没有 `adrp`、
条件分支用融合拼写（`beq`、`bgt` 等）而非 `b.eq`；
riscv64 汇编器用其标准语法、含点分助记符（`fadd.d`、
`lr.w`），但 `la`/`lla` 与 `%hi`/`%lo` 形式不接受同一翻
译单元内定义的符号，裸符号也不是访存操作数——全局的地
址改经一个 C 指针变量取。

内联汇编按目标区分是构造使然：块只由目标自己的汇编器汇
编，没有任何跨架构或跨语法回退。其它架构的寄存器或指令
名是编译错误——点名出错的名字、能识别时点名其所属架构、
并点名当前目标。微软风格面可用于 `x86_64`、`aarch64`、
`riscv64` 目标；`i386` 目标以点名目标的错误拒绝该构造；
`wasm32-wasi` 没有原生汇编层，同样不接受。

## 各生态包

npm、Python、Java 三个包内部用同一套布局：

```
<包根>/
├─ packaging-manifest.json     包内实际包含的 (宿主, 目标) 组合清单
├─ natives/<宿主-triple>/toolchain/<目标-triple>/tinyc[.exe]
└─ sysroot/<目标-triple>/      每目标一份，所有宿主共享
```

各包加载器的解析顺序一致：探测宿主 triple（环境变量
`TINYC_HOST_TRIPLE` 可覆盖探测），目标缺省等于宿主
（`TINYC_TARGET_TRIPLE` 可指定交叉目标），再在
`packaging-manifest.json` 里查该组合。包内没有该组合时报错，并
指明当前宿主、目标与包内可用组合。

### npm —— `@xnetx/tinyc`

```
npm install @xnetx/tinyc
```

原生文件放在按宿主分的子包 `@xnetx/tinyc-native-<宿主-triple>`
里，npm 作为可选依赖自动装上（主包自带 `natives/` 时也可独立
工作）。绑定用 koffi。

```js
const tcc = require('@xnetx/tinyc');

const code = tcc.runCli(['hello.c', '-o', 'hello']);   // 退出码
const [code2, output] = tcc.runCliCapture(['--version']);

const s = new tcc.State();
s.addIncludePath('/path/to/headers');     // 本地路径，原样使用
s.addFile('/path/to/libfoo.a');
s.compileString('int add(int a, int b){ return a + b; }');
const add = s.function('add', 'int', ['int', 'int']);
console.log(add(19, 23)); // 42
s.close();
```

IO 选项：`tcc.runCli(args, { io })` 接受 `'capture'`、
`tcc.IO.file(path)`、`tcc.IO.callback({ out: fn })`（fn 收到
Buffer），或任何 Node `Writable`。编译错误抛 `tcc.TinyCError`，
同时收集在 `s.errors` 里。

#### 例子

npm 包在 `examples/` 目录里随包带五个可运行的例子——每种
典型用法一个——`examples/build-all.sh` 能对着已安装的包
一键把五个全部编译一遍。全文见
[npm 包 README](packages/npm/README.zh-CN.md#例子)。

**01 —— 在 Node.js 进程内编译运行 C**（一个 `State` 在
进程内编译运行 `digest.c`，链入 PCRE2 与 mbedTLS）：

![例子 01：在 Node.js 进程内编译运行 C](packages/npm/examples/images/example-01-node-embedded.png)

**02 —— 命令行：编成原生可执行文件**（同一份源码，由双
形态文件以 `tcc` 命令的身份编译）：

![例子 02：编成原生可执行文件并运行](packages/npm/examples/images/example-02-cli-native.png)

**03 —— 交叉编译到 aarch64**（同一源码，在 `qemu-aarch64`
下输出一致）：

![例子 03：交叉编译到 aarch64 并在 qemu 下运行](packages/npm/examples/images/example-03-cross-aarch64.png)

**04 —— 把 C 程序编成单个 JavaScript 文件**（由浏览器里
的 WebAssembly 编译器编译，在页面中运行）：

![例子 04：单文件 JavaScript 产物在页面中运行](packages/npm/examples/images/example-04-browser-product.png)

**05 —— 裸机：cpu-only（平坦）程序**（底下没有任何操作
系统；链接时把该目标的服务镜像放到二进制旁边，形成
部署单元——镜像是独立组件，只在这一刻才下载）：

![例子 05：裸机载荷、它的部署单元与 qemu-system 下的串口输出](packages/npm/examples/images/example-05-flat-virt.png)

### Python —— `tinyc`

```
pip install tinyc
```

wheel 按宿主平台标签发布（`manylinux` x86_64 / aarch64、
`win_amd64`、`macosx` arm64 / x86_64），每个 wheel 带该宿主的
全部目标变体。绑定只用 `ctypes`，没有额外原生件。

```python
import ctypes, tinyc

code = tinyc.run_cli(["hello.c", "-o", "hello"])      # 退出码
code, output = tinyc.run_cli_capture(["--version"])   # 捕获的输出

with tinyc.State() as s:
    s.add_include_path("/path/to/headers")     # 本地路径，原样使用
    s.add_file("/path/to/libfoo.a")
    s.compile_string("int add(int a, int b){ return a + b; }")
    add = s.function("add", ctypes.c_int, ctypes.c_int, ctypes.c_int)
    assert add(19, 23) == 42
```

IO 选项：`tinyc.run_cli(args, io=...)` 接受 `"capture"`、
`tinyc.IO.file(path)`、`tinyc.IO.callback(out=my_fn)`（my_fn 收到
`bytes`），或任何二进制文件对象。编译错误抛 `tinyc.TinyCError`，
同时收集在 `s.errors` 里。

### Java —— Jar

服务器端 Java 包是一个 Jar，用 Panama FFM API（JDK 22 或更新，
运行时加 `--enable-native-access=ALL-UNNAMED`）。不用 JNI、不带
额外原生库——绑定层是纯 Java。首次使用时 Jar 把原生文件与
sysroot 解压到 `~/.cache/tinyc-java/<version>/`，之后复用该
目录。类在 `tinyc` 包下。

```java
try (TccSession s = TinyC.newSession()) {
    s.setOutputType(TinyC.TCC_OUTPUT_MEMORY);
    if (s.compileString("int add(int a, int b) { return a + b; }") != 0) {
        throw new IllegalStateException("compile failed");
    }
    s.relocate();
    MemorySegment fn = s.getSymbol("add");
    // 经 TinyC.functionHandle(...) 得到的 MethodHandle 调用它
}

int rc = TinyC.runCli("-o", "hello", "hello.c");   // 退出码
```

IO 是 `TccIO` 接口（`writeOut` / `writeErr` / `readIn`，按字节
传递），有现成的 stdio 实现、流适配实现与捕获实现。

### 安卓 —— AAR

安卓包是一个 AAR，按 ABI 带 `libtinyc.so`（带 JNI 入口的双形态
内核）——`arm64-v8a` ↔ `aarch64-linux-android`、`x86_64` ↔
`x86_64-linux-android`——toolchain 与 bionic sysroot 以 assets
形式携带。在设备上，宿主与目标同为安卓平台。

```gradle
dependencies {
    implementation files('libs/tinyc-android-release.aar')
}
```

```java
TinycAssets.Paths paths = TinycAssets.init(context);  // 调一次：把 assets 解压到 filesDir

try (Tinyc t = Tinyc.create(paths)) {
    t.setOutputType(Tinyc.OUTPUT_OBJ);
    t.addIncludePath("/data/user/0/com.example/files/mylib/include");
    t.compileString("int answer(void) { return 42; }");
    t.outputFile(new File(dir, "answer.o").getAbsolutePath());
}

int rc = Tinyc.runCli("-o", outPath, "-I", includeDir, sourcePath);
```

IO 是 `TinycIO`（流或字节块回调）。动态添加与其它包规则相同，
路径指应用沙盒内可读的真实文件。

### 浏览器 —— `tinyc-web`

把编译器编成 WebAssembly，每个目标一份模块，配 JavaScript 胶水
层与虚拟文件系统。宿主就是浏览器本身。

```
npm install tinyc-web
```

```js
import { loadTinyc } from 'tinyc-web';

const tinyc = await loadTinyc({ target: 'x86_64-linux-gnu', sysroot: true });
await tinyc.addFile('/src/main.c', 'int main(void) { return 0; }');
tinyc.callMain(['-c', '/src/main.c', '-o', '/out/main.o']);
const bytes = tinyc.exportFile('/out/main.o');   // Uint8Array
```

它还发布为单个经典脚本文件 `tinyc-web.js`，定义全局 `TinycWeb`，
API 与模块版相同——可直接经 CDN 引用：

```html
<script src="https://cdn.jsdelivr.net/npm/tinyc-web@0.1.0/tinyc-web.js"></script>
```

只有请求的目标模块会被按需加载。文件按内容管理：写用 `addFile` /
`addFileSync` / `addFileFromUrl`，读用 `readFile` / `readTextFile`
（编译产物用 `exportFile` / `exportBlob`），列举用
`listFiles(prefix)`，删用 `removeFile` / `clearFiles()`；
`await tinyc.whenIdle()` 是排队中的写入全部落盘的确认点。文件
内容持久化在 IndexedDB（每个目标一个库）；内存里只留路径索引与
一小份内容缓存。编译器模块自身的文件系统是 WasmFS：在 Web
Worker 里，其工作集挂在 OPFS（浏览器在磁盘上的源私有文件系统）
上（`tinyc.fsBackend === 'opfs'`）；在页面上下文里留在内存
（`'memory'`）。

运行遵循 run 规则、宿主为浏览器：只有默认目标 `wasm32-wasi` 的
产物能被浏览器执行。`tinyc.runWasmFile(path, options)` 运行已在
虚拟文件系统里的产物；`state.run(...)` 与
`callMain(['-run', ...])` 走同一个运行器。其它目标只能编译成
文件，对其发 run 请求会被以 `TinycRunNotSupportedError` 拒绝；
`tinyc.canRun` 报告一个实例属于哪种情况。程序若导入内置 WASI 与
libc 垫片之外的符号，由注册为 shim 的 JavaScript 函数提供
（`registerShim` / `registerShims`，分单次运行、实例、包级三层）。
另有 `TinycWorker` 接口（`tinyc-web/worker`）把实例放进 Web
Worker 里运行。在 state 上，`setOptions` 接受编译器风格的选项
串：路径、宏与库选项（`-I`、`-isystem`、`-L`、`-B`、`-D`、
`-U`、`-l`）经 state 自己的方法生效——`-l` 的名字在 state 形成
产物时加入——输出形式选项 `-c`/`-shared` 选择 state 的输出类
型，而 `-o`、`-E`、`-r` 与输入文件抛错并指名承载该意图的面；
其余选项转发给原生选项解析器。

### 工具库：`tinyc-tools`

与五个生态包并列，每次发布另带一个独立归档
`tinyc-tools-<version>.tar.gz`，装的是工具库。它们是库，不是
程序：每件是一个公共头加每目标一份预编译归档，链进使用者自己
的程序使用，字节搬运由调用方的 IO 回调完成（部署库自己不碰
文件系统）。

- `include/tinycdeploy.h` 加 `lib/<target>/libtinycdeploy.a`：
  部署面。把可启动磁盘镜像的布局算好并写出（GPT、一个 EFI
  系统分区（内含 UEFI 桩、payload 与服务镜像）、一个数据
  分区），来源字节由调用方提供；相同输入在任何宿主上产出
  逐字节相同的镜像。十二个目标都有归档。配套的 UEFI 桩由
  仓库内桩源构建，放在 `assets/`（`BOOTX64.EFI`、
  `BOOTAA64.EFI`）。
- `include/tinycelfman.h` 加 `lib/<target>/libtinycelfman.a`：
  ELF 依赖闭包清单面。按动态链接器的搜索规则走一个根 ELF
  对象及其 DT_NEEDED 闭包，产出清单片段，逐文件给出
  SHA-384。八个托管目标与 wasm32-wasi 有归档。三个平坦
  目标（`*-none`）不带 elfman 归档：该面需要 `memchr`、
  `qsort`、`strchr`、`strcmp`、`strlen`、`strrchr`，平坦
  运行时归档不提供这些符号，平坦消费者的链接闭合不了。
- `src/sevramfs.c`，附 `src/tinycsha384.c` 与
  `src/tinycsnp-ld.c`：SEV ramfs 工具以源码出货，形态即其
  使用形态：先用目标编译器编两个支持源，再经它运行工具
  本体（`tcc -run sevramfs.c`，`include/` 在包含路径上）。
  它生成被量度的 ramfs 清单、把清单注入 ramfs 镜像、并对
  镜像作量度。
- `assets/service-<arch>-peer-none.img` 加
  `assets/peerplan-<arch>.bin`，每个平坦架构一份
  （`x86_64`、`aarch64`、`riscv64`）：共驻席位的服务镜像
  与入口桩据以分区整机的分区计划。两者由同一次服务镜像
  构建产出、成对使用：计划里嵌着它那次构建的内核足迹。
  把这一对作为镜像的服务镜像源与 peer 计划源交给部署面，
  桩即把服务 Linux 与 payload 同级共驻地拉起、在它自己
  的 CPU 上运行。（组件按需下载取到的嵌套席位服务镜像是
  另一种构建、不带计划，桩在这个席位上会拒绝它。）

`tools-manifest.json` 逐文件列出归档内每个文件的 SHA-256，
下载后可按清单核对内容。其 `peer_pairs` 一节另登记每个
peer 对及其计划声明的内核足迹；包的校验步
（`packaging/tools_package.py verify`）会从每个镜像自己
的内核头重新导出足迹，计划与镜像不配对时点名报错。

## 已知限制

- **macOS 上的动态添加库：** TCC 只能加载它自己产出的目标文件
  与归档。clang / Xcode 产出的 `.o` 会被以 `unrecognized file
  type` 拒绝；clang 产出的 `.a` 里的 BSD 归档索引（`__.SYMDEF`）
  不被识别，其成员不会被拉出。系统库不受影响。
- **浏览器页面上下文：** 模块文件系统后端在那里是内存；OPFS
  磁盘后端只在 Web Worker 里可用。（包自己的虚拟文件系统在两种
  上下文里都持久化到 IndexedDB。）
- **以标准输入为源码：** 把 `-` 作为输入文件名时读的是进程的
  真实 stdin；这条路径不经 TCCIO 的 `read_in`。

## 从源码构建

```
bash build.sh            # 全目标矩阵 -> build/dist/<目标>/
bash build.sh host       # 宿主变体（目标 == 宿主）-> build/dist-host/
bash tests/run_all.sh    # 内核、IO、矩阵与各包测试
```

每个目标落在 `build/dist/<目标>/`，布局为：

```
bin/tinyc          双形态文件（bin/tcc 是指向它的符号链接）
include/           libtcc.h, tinyc_io.h
lib/tcc/           libtcc1.a 与 TCC 自带头文件（lib/tcc/include/）
manifest.json      目标、ISA 基线、outputs、文件位置
```

每个包在 `packages/<名>/` 下有自己的构建入口与 README。构建
浏览器包另需已激活的 Emscripten SDK（`emcc` 在 `PATH` 上）。

## 许可证

LGPL-2.1-or-later，与 TCC 本身的许可证相同。
