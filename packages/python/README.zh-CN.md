# tinyc for Python

[English](README.md) | **简体中文**

在 Python 里把 TinyC（TCC）当作可嵌入的编译器使用。本包按目标打包
一份双形态原生文件——同一个文件既是 `tcc` 命令、也是 libtcc 库——
连同它需要的头文件与库文件。绑定只用 `ctypes`，没有额外原生件。

## 安装

```
pip install tinyc
```

wheel 按宿主平台标签发布（`manylinux` x86_64 / aarch64、`win_amd64`、
`macosx` arm64 / x86_64）。wheel 内 `tinyc` 包用的是所有原生包共用
的统一布局：

```
tinyc/
├─ packaging-manifest.json     (host, target) 组合清单与组件索引
├─ natives/<host-triple>/toolchain/<target-triple>/tinyc[.exe]
└─ sysroot/<target-triple>/    宿主自身目标的 sysroot
```

一个 wheel 只自带与自己同宿主、同目标的那一个组合：宿主自身目标
的编译器与该目标的 sysroot。其余每个目标都是一对可下载组件——编
译器组件与 sysroot 组件——列在清单的 `components` 节里并带 sha256
哈希。第一次用到某个交叉目标时，本包自动下载这两个组件、按清单校
验哈希、解压进每用户组件缓存；之后的使用直接从缓存解析。平坦目标
的服务镜像是它自己的一个独立组件，不在 sysroot 组件里：只在编出
的程序真正引用服务面时才下载，时点就是链接把它放到产物旁边、形
成部署单元的那一刻。编译宿主
自身目标从不触发下载。组件的规范源是对应 GitHub Release 的附件；
部署可用 `TINYC_COMPONENT_BASE_URL` 设置把本包指向镜像源，用
`TINYC_COMPONENT_CACHE` 迁移缓存位置。

宿主 triple 由平台探测（`$TINYC_HOST_TRIPLE` 可覆盖探测，
`$TINYC_TRIPLE` 是它的别名）；目标缺省等于宿主
（`$TINYC_TARGET_TRIPLE` 可指定交叉目标）。`$TINYC_DIST` 覆盖查找
所用的包根，`$TINYC_NATIVE` 直接指向双形态文件本身，绕过清单查找。
wheel 内没有的组合会报错，并指明宿主、目标与包内可用的组合。宿主
与目标都只提供 64 位。

宿主/目标矩阵与 run 规则（编译出的程序只在目标就是宿主自身平台时
才能在进程内运行；交叉组合只编译成文件）见
[仓库 README](../../README.zh-CN.md)。

## 命令行式

```python
import tinyc

code = tinyc.run_cli(["hello.c", "-o", "hello"])   # 退出码
code, output = tinyc.run_cli_capture(["--version"])  # 捕获的输出
```

`run_cli` 把 argv[0] 填成原生文件自身的路径，使编译器能找到它自带
的头与库。宿主进程从不被结束；返回值是编译器的退出码。

## 会话式 API

```python
import ctypes, tinyc

with tinyc.State() as s:
    s.add_include_path("/path/to/headers")     # 本地路径，原样使用
    s.add_file("/path/to/libfoo.a")
    s.compile_string("int add(int a, int b){ return a + b; }")
    add = s.function("add", ctypes.c_int, ctypes.c_int, ctypes.c_int)
    assert add(19, 23) == 42
```

编译错误抛 `tinyc.TinyCError`，同时收集在 `s.errors` 里，不打印。

## 运行程序与装载映像

`State.run_mode(args, mode)` 带模式运行已编译程序的 `main`，返回
`RunStatus`：

```python
status = s.run_mode(["a", "b"], mode="subprocess")
status.kind       # "exited" 或 "signaled"
status.exit_code  # kind == "exited" 时
status.signal     # kind == "signaled" 时
```

模式 `"in-process"`（缺省）即 `run()`：程序与本进程共享地址空间，
崩溃与宿主同归于尽。模式 `"subprocess"` 在子进程中运行程序并报告
其终止方式——退出码，或杀死它的信号——宿主存活。两种模式都不是
安全沙箱：子进程与本进程同凭据。

`tinyc.load_image(path)` 与 `tinyc.load_image_memory(data)` 用
用户态装载器装入可执行映像（ELF 宿主上是 ELF，Windows 上是 PE）：
映像由装载器自己映射、重定位、绑定后运行，不经系统装载器、不从
磁盘执行文件。只支持位置无关映像；映像旁边的依赖由装载器递归
装入，其余依赖取自宿主进程。`Image.run(args, mode)` 以同样两种
模式运行映像；`Image.symbol(name)` 返回导出符号的地址。

## 宿主函数

`add_symbol` 把一个 Python 可调用对象注册成编译产物可按名字直接
调用的宿主函数（`tcc_add_symbol`）；签名写法与 `State.function`
一致：

```python
s.add_symbol("host_mul", lambda a, b: a * b,
             ctypes.c_int, ctypes.c_int, ctypes.c_int)
s.compile_string("extern int host_mul(int, int);\n"
                 "int use_host(void){ return host_mul(6, 7); }")
```

作用域：注册的是本进程的地址，只在进程内运行成立——MEMORY 输出，
经 `run()` 或 `function()` 触达。文件输出不支持：注册过宿主符号
后，`output_file()` 直接报错，不会产出把本进程地址写死的文件。

## 输出（IO）

编译器输出走 TCCIO 接口。缺省是进程的真实 stdout/stderr。其它
选择：

```python
tinyc.run_cli(args, io="capture")                      # 经 run_cli_capture
tinyc.run_cli(args, io=tinyc.IO.file("build.log"))     # 写到文件
tinyc.run_cli(args, io=tinyc.IO.callback(out=my_fn))   # my_fn(bytes)
tinyc.run_cli(args, io=open("log", "wb"))              # 任何二进制文件对象
```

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
python3 bundle_native.py   # 先跑 ../../build.sh
python3 -m unittest discover -s tests
```
