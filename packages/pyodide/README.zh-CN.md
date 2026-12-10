# tinyc 的 Pyodide 版

[English](README.md) | **简体中文**

TinyC（TCC）在 Pyodide 里的嵌入式编译器包。本包自带 tinyc-web
的 JavaScript 构建与每个目标一份的编译器信封，并自行完成全部
加载：`import tinyc_web` 即完成接入——不要求宿主页面预加载、
不需要用户写任何 JavaScript 胶水。sysroot 信封不随包（按需打包
改版后）：每个目标的 sysroot 信封是对应 GitHub Release 的独立
附件，第一次用到该目标时从部署以 `TINYC_COMPONENT_BASE_URL`
环境变量配置的 sysroot 基址按目标取回。平坦目标的服务镜像也
不在它的 sysroot 信封里：它有自己的信封
（`svcimg-<target>.tinyc.js`），与 sysroot 一同注册，只在链接
真正要旁置它时才取回——从不引用服务面的程序永远不触发。

API 与原生 `tinyc` 包对齐（`State`、`run_cli`、
`run_cli_capture`、`IO`、`TinyCError`、`TCC_OUTPUT_*`
常量）。底座是 tinyc-web 的 JavaScript `TinycState`，经
Pyodide 代理握住。

`export_runnable_js(path)` 把实例虚拟 FS 里已编译的 wasm32
产物导出为单个 JS 产物文件（浏览器包的
`Tinyc.exportRunnableJs` 形态），返回其文本。主产物以可运行
JS bundle 出去：自带它的运行时——自身闭包的工具链单元内嵌
在内——并在 needed 清单里声明用户的 side 模块；从不内嵌
它们。side 模块（`-shared` 库）以完整 side 模块文件出去，
同一形态、库身份：它自己的运行时与单元装在一个文件里、
带该身份登记，放在按名装载它的主产物旁边——经产物的
needed 清单，或经任何清单都不记录的那个 `dlopen` 调用。
链接时加 `-rdynamic` 的产物带双重身份，既能 run、也能
作为库装载。这里同样是单元字节不经过 API。

同一条规则决定 `State.output_file` 与 `run_cli` 的输出路径
往 Python 文件系统写回什么：wasm32 主产物写为它的可运行 JS
包，侧载模块写为它的完整 side 模块文件，其余输出按字节原样
写回。

## 安装

在本目录构建 wheel，再装入 Pyodide 环境（例如用
`micropip`）：

```
python -m pip wheel . -w dist
```

## 快速上手

```python
import tinyc_web

with tinyc_web.State() as s:
    s.compile_string("int add(int a, int b) { return a + b; }")
    add = s.function("add")
    assert add(19, 23) == 42

code, out = tinyc_web.run_cli_capture(["--version"])
```

在页面主线程上本包走异步档：同样的调用返回可等待对象，
使用时加 `await`（`await s.compile_string(...)`、
`add = await s.function("add")`、`await add(19, 23)`）。
在 worker 里走同步档，上面的写法直接可用。档位在 import
时判定一次。

同步档用 Pyodide 的 `run_sync` 等待初始化完成，因此第一个
触碰本包的 Python 入口必须是 promising 入口——用
JavaScript 的说法，经 `callPromising` 调用它（或使用启用
JSPI 的 Pyodide 构建）。异步档没有这个要求。

## 目标

默认目标是 `wasm32-wasi`：代码编译成 WebAssembly 并就地
运行。其它自带目标用于交叉编译（例如产出 `x86_64-linux-gnu`
的 ELF 目标文件）。import 前可用 `$TINYC_TARGET_TRIPLE`
选择目标；`tinyc_web.bundled_targets()` 列出包内携带的
目标，`tinyc_web.target_triple()` 返回当前生效的目标。

## 文件与 IO

编译器在 tinyc-web 的虚拟文件系统里工作。`compile_file`
点名的文件、`run_cli` 的输入与 `-o` 产物会在 Python 文件
系统与虚拟文件系统之间自动搬运：输入在虚拟侧缺失时
上传，产物在调用后写回。

`IO` 与原生包同一表面——`stdio`、`null`、`buffer`、
`file`、`callback`——在 Python 表面上传输字节。某个
state 的 IO 接收该 state 的诊断与它运行的程序的输出；
`run_cli` 的 IO 还接收编译器自身的输出（`--version`、
`-E` 等）。与原生包的差异：

- `IO.fd(...)` 在这里没有对应物，调用即抛 `TinyCError`。
- `State.function(...)` 只承载数值参数与返回值；更丰富的
  签名走 `State.run` 或 `run_cli`。
- 这里没有宿主二进制，因此没有 `host_triple`、
  `native_path`、`dist_dir`、`resolve_native`；
  `assets_dir()` 指向包内自带文件。

## 包布局

```
tinyc_web/
├─ __init__.py       API 表面
├─ _bootstrap.py     档位判定与自举初始化
└─ assets/           tinyc-web 的 JS 构建、编译器信封与
                     各目标 sysroot
bundle_assets.py     从 ../browser 重建 assets/
tests/               共用用例表与两档运行器
```

`bundle_assets.py` 从同级的 tinyc-web 包当前构建重新生成
`assets/`（其 JavaScript 源码现编打包；编译器与 sysroot
信封取自它的资产文件）。`../browser` 里尚未构建出编译器
模块的目标会被跳过。

为全部九个目标重新生成已提交资产，需要先走仓库的完整
构建，因为每个目标的 sysroot 信封都带着该目标的
`libtcc1.a`：

```
./build.sh                        # 仓库根：产出全部 9 目标的 build/dist/<triple>
cd packages/browser
for t in wasm32-wasi x86_64-linux-gnu aarch64-linux-gnu \
         riscv64-linux-gnu x86_64-windows aarch64-linux-android \
         x86_64-linux-android arm64-apple-darwin x86_64-apple-darwin; do
  TARGET=$t ./build.sh            # 需要已激活的 Emscripten SDK（3.1.64）
done
cd ../pyodide
python3 bundle_assets.py          # 重写 tinyc_web/assets/
python3 -c "import json; print(len(json.load(open('tinyc_web/assets/targets.json'))['targets']))"
                                  # 九个目标全部打包时输出 9
```

`bundle_assets.py` 解析各目标 `libtcc1.a` 的顺序与
`../browser/build-sysroot-envelopes.mjs` 相同：`wasm32-wasi`
取 wasm32 浏览器构建自身的 `build/wasm32-src/libtcc1.a`，
其余先取 `build/dist/<triple>/lib/tcc/libtcc1.a`（Windows
目标在 `lib/tcc/win32/lib/` 下），再取 Python 包已 staged
的 sysroot，最后取 wasm-backend 安装树。再生后用 Node
harness 验证——它按已提交形态原样消费资产：

```
cd tests && npm ci && node run_node.mjs   # NODE SYNC TIER: PASS，15/15
```

## 测试

`tests/cases.py` 是一份两档共用的用例表：

```
cd tests && npm install        # 提供 pyodide
node run_node.mjs               # 同步档，Node worker
node run_page.mjs               # 异步档，Chromium 页测
```
