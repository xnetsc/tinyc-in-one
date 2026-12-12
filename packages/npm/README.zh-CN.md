# tinyc for Node.js

[English](README.md) | **简体中文**

在 Node.js 里把 TinyC（TCC）当作可嵌入的编译器使用。本包按目标打包
一份双形态原生文件——同一个文件既是 `tcc` 命令、也是 libtcc 库——
连同它需要的头文件与库文件，并用 koffi 驱动它。

## 安装

```
npm install @xnetx/tinyc
```

你所在宿主的原生文件放在按宿主分的子包
`@xnetx/tinyc-native-<host-triple>` 里，npm 会把它作为可选依赖自动
装上。主包自带 staged 文件时也可独立工作。两种情况下，包根之下的
布局都是所有原生包共用的统一布局：

```
<package root>/
├─ packaging-manifest.json     (host, target) 组合清单与组件索引
├─ natives/<host-triple>/toolchain/<target-triple>/tinyc[.exe]
└─ sysroot/<target-triple>/    宿主自身目标的 sysroot
```

一个包只自带与自己同宿主、同目标的那一个组合：宿主自身目标的编
译器与该目标的 sysroot。其余每个目标都是一对可下载组件——编译器
组件与 sysroot 组件——列在清单的 `components` 节里并带 sha256
哈希。第一次用到某个交叉目标时，本包自动下载这两个组件、按清单
校验哈希、解压进每用户组件缓存；之后的使用直接从缓存解析。平坦
目标的服务镜像是它自己的一个独立组件，不在 sysroot 组件里：只
在编出的程序真正引用服务面时才下载，时点就是链接把它放到产物
旁边、形成部署单元的那一刻。编译宿主自身目标从不触发下载。
组件的规范源是对应 GitHub Release 的
附件；部署可用 `TINYC_COMPONENT_BASE_URL` 设置把本包指向镜像源，
用 `TINYC_COMPONENT_CACHE` 迁移缓存位置。

查找根的顺序是：`$TINYC_DIST`、已安装的子包、然后本包自身。宿主
triple 由平台探测（`$TINYC_HOST_TRIPLE` 可覆盖探测，`$TINYC_TRIPLE`
是它的别名）；目标缺省等于宿主（`$TINYC_TARGET_TRIPLE` 可指定交叉
目标）。`$TINYC_NATIVE` 直接指向双形态文件本身，绕过清单查找。包内
没有的组合会报错，并指明宿主、目标与包内可用的组合。宿主与目标都
只提供 64 位。

宿主/目标矩阵与 run 规则（编译出的程序只在目标就是宿主自身平台时
才能在进程内运行；交叉组合只编译成文件）见
[仓库 README](../../README.zh-CN.md)。

## 命令行式

```js
const tcc = require('@xnetx/tinyc');

const code = tcc.runCli(['hello.c', '-o', 'hello']);  // 退出码
const [code2, output] = tcc.runCliCapture(['--version']);
```

`runCli` 把 argv[0] 填成原生文件自身的路径，使编译器能找到它自带的
头与库。宿主进程从不被结束；返回值是编译器的退出码。

## 会话式 API

```js
const s = new tcc.State();
s.addIncludePath('/path/to/headers');     // 本地路径，原样使用
s.addFile('/path/to/libfoo.a');
s.compileString('int add(int a, int b){ return a + b; }');
const add = s.function('add', 'int', ['int', 'int']);
console.log(add(19, 23)); // 42
s.close();
```

编译错误抛 `tcc.TinyCError`，同时收集在 `s.errors` 里，不打印。

## 例子

本包的 `examples/` 目录带五个可直接运行的小程序，每种典型
用法一个。每个例子自成一体（源码加一个 `run.sh`），
`examples/build-all.sh` 能对着已安装的包一键把五个全部
编译一遍：

```
cd node_modules/@xnetx/tinyc/examples   # 或本包根目录
./build-all.sh                          # 编译全部五个
./01-node-embedded/run.sh               # 运行其中一个
```

01–03 共用同一份 C 程序（`digest.c`），一字不改：用 PCRE2
命名组匹配从一句话里找出电子邮件地址，再用 mbedTLS 算出
该地址的 SHA-256——两个随包默认库做实事，输出确定。

### 01 —— 在 Node.js 进程内编译运行 C

会话式 API 的完整走法：一个 `State` 在本进程内编译
`digest.c`，链入 PCRE2 与 mbedTLS crypto，在进程内运行
程序的 `main`。（静态归档在源码编译之后加入：归档成员按
编译产生的未定义符号选取，与命令行上「源文件在 -l 之前」
是同一条顺序规则。）

源码：`examples/01-node-embedded/run.js`（+ `digest.c`）·
运行：`./01-node-embedded/run.sh`

![例子 01：在 Node.js 进程内编译运行 C](examples/images/example-01-node-embedded.png)

### 02 —— 命令行：编成原生可执行文件

同一份 `digest.c`，由双形态文件以 `tcc` 命令的身份编成
原生可执行文件，再独立运行：

```
tinyc digest.c -lpcre2 -lmbedcrypto -o digest
./digest
```

源码：`examples/02-cli-native/digest.c` ·
运行：`./02-cli-native/run.sh`

![例子 02：编成原生可执行文件并运行](examples/images/example-02-cli-native.png)

### 03 —— 交叉编译到 aarch64

同一个包里还带着 aarch64 编译器：同一份源码不离开宿主
即可编成 `aarch64-linux-gnu` 目标，并在 `qemu-aarch64`
下运行。输出与原生运行逐字一致——同一源码、同一批库、
另一个目标。

源码：`examples/03-cross-aarch64/digest.c` ·
运行：`./03-cross-aarch64/run.sh`

![例子 03：交叉编译到 aarch64 并在 qemu 下运行](examples/images/example-03-cross-aarch64.png)

### 04 —— 把 C 程序编成单个 JavaScript 文件（浏览器）

配合姊妹包 `tinyc-web`，编译器自身（已编成 WebAssembly）
把 `guest.c` 编成一个自包含的 JavaScript 产物。页面引入
产物文件并调用 `TinycProduct.run()` 即可运行，别无所需。
`build-product.mjs` 驱动无头 Chromium 构建产物并运行页面。

源码：`examples/04-browser-product/guest.c` ·
运行：`./04-browser-product/run.sh`

![例子 04：单文件 JavaScript 产物在页面中运行](examples/images/example-04-browser-product.png)

### 05 —— 裸机：cpu-only（平坦）程序

`x86_64-none` 编译器把 `payload.c`——底下没有任何操作
系统——对着随包的平台库编译。载荷经串口控制台打印，并
通过平台库的数据面 API 探测 CPU 的虚拟化能力。因载荷
引用了虚拟化面，链接时形成一个*部署单元*：编译器把该
目标的对等服务镜像 `service-x86_64-peer-none.img` 与其
分区计划 `peerplan-x86_64.bin` 放到产物二进制
旁边——这一对是独立组件，只在这一刻（经包 API，本例子的
编译走的就是它）才下载，不引用服务面的程序永远不下。
例子随后把平坦二进制打包进 BIOS 磁盘镜像（引导桩
是仓库的，位于 `tests/tinycplat/stubs/`），并在
`qemu-system-x86_64` 下启动。

源码：`examples/05-flat-virt/payload.c` ·
运行：`./05-flat-virt/run.sh`

![例子 05：裸机载荷、它的部署单元与 qemu-system 下的串口输出](examples/images/example-05-flat-virt.png)

## 运行程序与装载映像

`State#run(args, mode)` 带模式运行已编译程序的 `main`，返回其
终止状态：

```js
const status = s.run([], 'subprocess');
// { kind: 'exited', exitCode: 42 } 或 { kind: 'signaled', signal: 11 }
```

模式 `'in-process'`（缺省）在本进程内运行程序：与进程共享地址
空间，崩溃与宿主同归于尽。模式 `'subprocess'` 在子进程中运行并
报告其真实终止状态——退出码，或杀死它的信号——宿主存活。两种
模式都不是安全沙箱：子进程与本进程同凭据。

`tcc.loadImage(path)` 与 `tcc.loadImageMemory(buffer)` 用用户态
装载器装入可执行映像（ELF 宿主上是 ELF，Windows 上是 PE）：映像
由装载器自己映射、重定位、绑定后运行，不经系统装载器、不从磁盘
执行文件。只支持位置无关映像；映像旁边的依赖由装载器递归装入，
其余依赖取自宿主进程。`image.run(args, mode)` 以同样两种模式
运行映像；`image.symbol(name)` 返回导出符号的地址。

## 宿主函数

`addSymbol` 把一个 JS 函数注册成编译产物可按名字直接调用的宿主
函数（`tcc_add_symbol`）；签名写法与 `State#function` 一致：

```js
s.addSymbol('host_mul', (a, b) => a * b, 'int', ['int', 'int']);
s.compileString('extern int host_mul(int, int);\n' +
  'int use_host(void){ return host_mul(6, 7); }');
```

作用域：注册的是回调进本进程的指针，只在进程内运行成立——MEMORY
输出 relocate 之后，经 `function()` 触达。文件输出不支持：注册
过宿主符号后，`outputFile()` 直接报错，不会产出把本进程地址写死
的文件。Windows 上带宿主符号的子进程 `run()` 同样直接报错：镜像
转移无法把 JS 回调带进子进程，子进程里没有这份注册。POSIX 上子
进程是本进程的 fork，继承这份注册，run 如实报告子进程的真实结
局。注册由 State 持有到 `close()`。

## 输出（IO）

编译器输出走 TCCIO 接口。缺省是进程的真实 stdout/stderr。其它
选择：

```js
tcc.runCli(args, { io: 'capture' });                    // 经 runCliCapture
tcc.runCli(args, { io: tcc.IO.file('build.log') });     // 写到文件
tcc.runCli(args, { io: tcc.IO.callback({ out: fn }) }); // fn(Buffer)
tcc.runCli(args, { io: process.stdout });               // 任何 Writable
```

IO 回调在调用线程上同步执行，与编译器的同步 IO 调用相匹配。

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

## 测试

```
node bundle_native.js   # 先跑 ../../build.sh
npm test
```
