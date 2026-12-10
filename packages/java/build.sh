#!/usr/bin/env bash
# 构建 TinyC 的 Java 包：dist/tinyc.jar。
# 轮 212 形状：jar 内只有类文件、packaging-manifest.json（全部组合
# 标 component，带 components 节）与 tinyc-native.properties，不带
# 任何原生文件；运行时按宿主 triple 解析组合，首次用到时从组件
# 基址下载该组合的 compiler 与 sysroot 组件、按清单 sha256 校验、
# 解压进共享组件缓存。全量统一布局暂存到 build/full-stage（导出
# 核对与 test-runtime 从那里取），组件归档切到 build/components-out
# （CI 上传、release job 发布为 Release 附件）。需要 JDK 22+
# （Panama FFM）。
#
# 两种形态：
#   build.sh            单宿主：只 staging 构建宿主到 full-stage（各
#                       宿主 CI job 用的形态；每个 job 产自己的 jar，
#                       跑自己的测试）。
#   build.sh --fat      fat：一次 staging 全部 5 个宿主（x86_64 /
#                       aarch64 Linux、x86_64 Windows、arm64 / x86_64
#                       macOS）到 full-stage，清单含全部宿主的组合，
#                       组件含全部宿主的 compiler；须用
#                       --dist（可重复）或 TINYC_DIST_DIRS（空格分隔）
#                       给齐 5 个宿主的 dist（release 汇聚 job 从各 job
#                       的 dist tarball 解出它们后调用；TINYC_DIST_DIR
#                       单值仍受支持）。fat 形态要求 5 个宿主各有
#                       host == target 的原生组合在位，否则报错退出
#                       （本地试跑可用 TINYC_FAT_ALLOW_PARTIAL=1 放宽）。
#                       各宿主二进制的导出表核对仍由各宿主自己的 CI job
#                       负责（它们在单宿主形态下跑本脚本）；fat 组装只
#                       核对清单与文件在位。
set -euo pipefail
cd "$(dirname "$0")"

# ---- 参数：--fat 与 --dist（可重复） ----
FAT=0
DIST_ARGS=()
while [ $# -gt 0 ]; do
  case "$1" in
    --fat) FAT=1; shift ;;
    --dist) [ $# -ge 2 ] || { echo "error: --dist needs a directory" >&2; exit 1; }
      DIST_ARGS+=("$2"); shift 2 ;;
    *) echo "error: unknown argument: $1" >&2; exit 1 ;;
  esac
done
[ -n "${TINYC_FAT_JAR:-}" ] && FAT=1

ROOT=$(cd ../.. && pwd)
BUILD=build
DIST=dist
JARROOT=$BUILD/jarroot
FULLSTAGE=$BUILD/full-stage
COMPOUT=$BUILD/components-out

# ---- JDK 定位：按版本逐个核验候选，取第一个主版本号 >= 22 的 ----
# 候选顺序：JAVA_HOME、JAVA_HOME_25_X64、JAVA_HOME_25_ARM64、JAVA_HOME_25、
# ~/workspace/envs/jdk-25、/usr/lib/jvm 系统 JVM、PATH 中的 javac。
# 多 JDK 环境里 JAVA_HOME 可能指向低版本，只认它会误用旧版编译。
javac_major() {
  local out ver major
  out=$("$1" -version 2>&1) || return 1
  ver=$(printf '%s\n' "$out" | grep -oE '[0-9]+(\.[0-9]+)*' | head -n 1) || return 1
  [ -n "$ver" ] || return 1
  major=${ver%%.*}
  if [ "$major" = "1" ]; then major=$(printf '%s' "$ver" | cut -d. -f2); fi
  printf '%s' "$major"
}

resolve_jdk_bin() {
  local cand major javac
  for cand in "${JAVA_HOME:-}" "${JAVA_HOME_25_X64:-}" "${JAVA_HOME_25_ARM64:-}" \
              "${JAVA_HOME_25:-}" "$HOME/workspace/envs/jdk-25" \
              /usr/lib/jvm/java-25-openjdk-amd64 /usr/lib/jvm/java-21-openjdk-amd64; do
    [ -n "$cand" ] || continue
    [ -x "$cand/bin/javac" ] || continue
    major=$(javac_major "$cand/bin/javac") || continue
    if [ "$major" -ge 22 ]; then printf '%s' "$cand/bin"; return 0; fi
  done
  if javac=$(command -v javac 2>/dev/null); then
    major=$(javac_major "$javac") || major=0
    if [ "$major" -ge 22 ]; then dirname "$javac"; return 0; fi
  fi
  return 1
}

JDK_BIN=$(resolve_jdk_bin) || {
  echo "error: JDK 22 or newer is required (Panama FFM); no candidate JDK qualifies" >&2
  exit 1
}
JAVAC="$JDK_BIN/javac"; JAR="$JDK_BIN/jar"

# ---- 构建宿主 triple（决定 staging 哪些二进制进 jar；仅 64 位） ----
# Windows 宿主上构建走 Git Bash/MSYS2/Cygwin 的 shell，其 uname -s 是
# MINGW64_NT*/MSYS_NT*/CYGWIN_NT*，宿主本体是原生 Windows（MinGW PE）。
OS=$(uname -s)
ARCH=$(uname -m)
case "$OS/$ARCH" in
  Linux/x86_64)  HOST_TRIPLE=x86_64-linux-gnu ;;
  Linux/aarch64) HOST_TRIPLE=aarch64-linux-gnu ;;
  Linux/riscv64) HOST_TRIPLE=riscv64-linux-gnu ;;
  Darwin/arm64)  HOST_TRIPLE=arm64-apple-darwin ;;
  Darwin/x86_64) HOST_TRIPLE=x86_64-apple-darwin ;;
  MINGW64_NT*/x86_64|MSYS_NT*/x86_64|CYGWIN_NT*/x86_64)
    HOST_TRIPLE=x86_64-w64-mingw32 ;;
  */i386|*/i486|*/i586|*/i686)
    echo "unsupported build arch: $ARCH (32-bit hosts are not supported)" >&2; exit 1 ;;
  *) echo "unsupported build host: $OS/$ARCH" >&2; exit 1 ;;
esac
HOST_TRIPLE="${TINYC_HOST_TRIPLE:-${TINYC_TRIPLE:-$HOST_TRIPLE}}"

VERSION="$(tr -d '[:space:]' < "$ROOT/vendor-tinycc/VERSION")-java1"
# 发行版本（组件归档名、清单 components 节、缓存键）：本包自身没有
# 发行版本字段，取 $TINYC_DIST_VERSION 或 npm package.json（发版
# bump 集合里的版本文件，与 Python bundle 同一来源）。
DIST_VERSION="${TINYC_DIST_VERSION:-}"
if [ -z "$DIST_VERSION" ]; then
  DIST_VERSION=$(python3 -c "import json; print(json.load(open('$ROOT/packages/npm/package.json'))['version'])")
fi

rm -rf "$BUILD"
mkdir -p "$JARROOT" "$FULLSTAGE" "$DIST"

# ---- 统一布局 staging：natives/ + sysroot/ + packaging-manifest.json ----
# 5 个发布宿主（与 packaging/stage_layout.py 的 PLANNED_HOSTS 一致）。
ALL_HOSTS="x86_64-linux-gnu aarch64-linux-gnu x86_64-w64-mingw32 arm64-apple-darwin x86_64-apple-darwin"
if [ "$FAT" = 1 ]; then
  # fat 形态的 dist 来源（按顺序，后者补前者）：--dist 参数、
  # TINYC_DIST_DIRS（空格分隔）、TINYC_DIST_DIR（单值），最后是
  # 本机构建的 build/dist 与 build/dist-host（存在才用）。
  # 空数组展开一律用 ${arr[@]+...} 形式：macOS 的 bash 3.2 在
  # set -u 下展开已设但为空的数组会报 unbound variable（bash 4.4+
  # 才容忍），本文件在 mac job 上以 /bin/bash 跑，须按 3.2 语义写。
  FAT_DISTS=(${DIST_ARGS[@]+"${DIST_ARGS[@]}"})
  # shellcheck disable=SC2206
  [ -n "${TINYC_DIST_DIRS:-}" ] && FAT_DISTS+=(${TINYC_DIST_DIRS})
  [ -n "${TINYC_DIST_DIR:-}" ] && FAT_DISTS+=("$TINYC_DIST_DIR")
  [ -d "$ROOT/build/dist" ] && FAT_DISTS+=("$ROOT/build/dist")
  [ -d "$ROOT/build/dist-host" ] && FAT_DISTS+=("$ROOT/build/dist-host")
  # 去重（保序），stage_layout 按顺序取第一个可用的 dist。
  FAT_DISTS=($(printf '%s\n' ${FAT_DISTS[@]+"${FAT_DISTS[@]}"} | awk '!seen[$0]++'))
  [ "${#FAT_DISTS[@]}" -gt 0 ] || { echo "error: fat jar needs at least one dist directory (--dist or TINYC_DIST_DIRS)" >&2; exit 1; }
  STAGE_HOSTS=()
  STAGE_DISTS=()
  for h in $ALL_HOSTS; do STAGE_HOSTS+=(--host "$h"); done
  for d in "${FAT_DISTS[@]}"; do STAGE_DISTS+=(--dist "$d"); done
  python3 "$ROOT/packaging/stage_layout.py" --root "$FULLSTAGE" \
    "${STAGE_HOSTS[@]}" "${STAGE_DISTS[@]}"
  # fat 清单核对：5 个宿主必须都在位、每宿主有 host == target 的
  # 原生组合（没有它该宿主连一个可跑的二进制都没有）；sysroot 每
  # 目标只存一份（stage_layout 的结构保证，此处只核数）。
  TINYC_FAT_ALLOW_PARTIAL="${TINYC_FAT_ALLOW_PARTIAL:-}" python3 - "$FULLSTAGE/packaging-manifest.json" <<'PYEOF'
import json, os, sys
mf_path = sys.argv[1]
mf = json.load(open(mf_path))
hosts = mf.get("hosts", [])
combos = mf.get("combinations", [])
want = ["x86_64-linux-gnu", "aarch64-linux-gnu", "x86_64-w64-mingw32",
        "arm64-apple-darwin", "x86_64-apple-darwin"]
missing = [h for h in want if h not in hosts]
no_native = [h for h in want
             if not any(c["host"] == h and c["target"] == h for c in combos)]
targets = sorted({c["target"] for c in combos})
root = os.path.dirname(mf_path)
sysroots = sorted(d for d in os.listdir(os.path.join(root, "sysroot"))
                  if os.path.isdir(os.path.join(root, "sysroot", d)))
print(f"fat jar: hosts staged {sorted(hosts)} ({len(combos)} combinations, "
      f"targets {targets}, sysroots {sysroots})")
if missing or no_native:
    print(f"ERROR: fat jar is missing hosts {missing} / "
          f"hosts without a native combination {no_native}", file=sys.stderr)
    if os.environ.get("TINYC_FAT_ALLOW_PARTIAL") != "1":
        sys.exit(1)
    print("WARNING: partial fat jar allowed by TINYC_FAT_ALLOW_PARTIAL=1",
          file=sys.stderr)
if sysroots != targets:
    print(f"ERROR: sysroot set {sysroots} != target set {targets}",
          file=sys.stderr)
    sys.exit(1)
PYEOF
else
  python3 "$ROOT/packaging/stage_layout.py" --root "$FULLSTAGE" --host "$HOST_TRIPLE"
fi

# staged 的二进制名与 stage_layout 一致（取 dist 清单 dual_file 的基名）：
# PE 宿主是 tinyc.exe，其余宿主是 tinyc。
NATIVE_NAME=tinyc
case "$HOST_TRIPLE" in
  *-w64-mingw32) NATIVE_NAME=tinyc.exe ;;
esac
STAGED_BIN="$FULLSTAGE/natives/$HOST_TRIPLE/toolchain/$HOST_TRIPLE/$NATIVE_NAME"
[ -f "$STAGED_BIN" ] || { echo "native (host == target) build not staged: $STAGED_BIN" >&2; exit 1; }
echo "$NATIVE_NAME" > "$BUILD/native-name.txt"

# 导出表核对：tcc_new 必须在；main/tinyc_main 缺失只警告（runCli 不可用）。
# ELF 宿主上导出就在 staged 文件的动态符号表里（nm -D）。PE 宿主的
# 导出在导出表里，nm -D 读不到（报 no symbols），用 objdump -p 的
# [Ordinal/Name Pointer] 表核对——那正是运行时按名解析所见的集合。
# Darwin 的双形态文件是 Mach-O 可执行文件，没有动态符号表，导出在它
# 内嵌的 __TINYC,__dylib 段（构建时以 -sectcreate 嵌入的那份 dylib）
# 里：先把该段按其 Mach-O 段头解出，再对解出的 dylib 做同一条核对。
if [ "$OS" = "Darwin" ]; then
  CHECK_BIN="$BUILD/staged-libtinyc.dylib"
  python3 - "$STAGED_BIN" "$CHECK_BIN" <<'PYEOF'
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
data = open(src, "rb").read()
if data[:4] == b"\xcf\xfa\xed\xfe":    # MH_MAGIC_64, little-endian
    fmt = "<"
elif data[:4] == b"\xfe\xed\xfa\xcf":  # MH_CIGAM_64, big-endian
    fmt = ">"
else:
    sys.exit(f"not a 64-bit Mach-O file: {src}")
ncmds = struct.unpack_from(fmt + "I", data, 16)[0]
off = 32  # sizeof(mach_header_64)
for _ in range(ncmds):
    cmd, cmdsize = struct.unpack_from(fmt + "II", data, off)
    if cmd == 0x19:  # LC_SEGMENT_64
        segname = data[off + 8:off + 24].split(b"\0")[0]
        nsects = struct.unpack_from(fmt + "I", data, off + 64)[0]
        soff = off + 72  # sizeof(segment_command_64)
        for _ in range(nsects):
            sectname = data[soff:soff + 16].split(b"\0")[0]
            size = struct.unpack_from(fmt + "Q", data, soff + 40)[0]
            offset = struct.unpack_from(fmt + "I", data, soff + 48)[0]
            if segname == b"__TINYC" and sectname == b"__dylib":
                open(dst, "wb").write(data[offset:offset + size])
                sys.exit(0)
            soff += 80  # sizeof(section_64)
    off += cmdsize
sys.exit(f"no __TINYC,__dylib section in {src}")
PYEOF
  # 注意：不用 grep -q（它在首个匹配后就退出，nm 写已关闭的管道会
  # 得 SIGPIPE；在 set -o pipefail 下管道返回 nm 的 141 而非 grep 的
  # 0，检查会随机失败——实测 30 次里 17 次。去掉 -q 让 grep 读完。
  nm -gU "$CHECK_BIN" | grep -E ' [Tt] _?tcc_new$' >/dev/null \
    || { echo "ERROR: tcc_new not exported by the dylib embedded in $STAGED_BIN" >&2; exit 1; }
  if nm -gU "$CHECK_BIN" | grep -E ' [Tt] _?(tinyc_main|main)$' >/dev/null; then
    echo "native: main entry exported"
  else
    echo "WARNING: no main/tinyc_main exported, runCli will be unavailable" >&2
  fi
elif [ "$HOST_TRIPLE" = "x86_64-w64-mingw32" ]; then
  PE_EXPORTS=$(objdump -p "$STAGED_BIN" | sed -n '/\[Ordinal\/Name Pointer\] Table/,$p')
  # objdump prints this table in two shapes depending on the binutils
  # build: "[  13] tcc_new" or "[  13] +base[  14]  000d tcc_new"; the
  # Windows build also terminates lines with CRLF. Anchor on the
  # bracketed ordinal at the start and the export name at the end of
  # the line, tolerating trailing whitespace/CR; both shapes pass.
  grep -qE '\[[ 0-9]+\].* tcc_new[[:space:]]*$' <<<"$PE_EXPORTS" \
    || { echo "ERROR: tcc_new not exported by $STAGED_BIN" >&2; exit 1; }
  if grep -qE '\[[ 0-9]+\].* (tinyc_main|main)[[:space:]]*$' <<<"$PE_EXPORTS"; then
    echo "native: main entry exported"
  else
    echo "WARNING: no main/tinyc_main exported, runCli will be unavailable" >&2
  fi
else
  # 不用 grep -q：见 Darwin 分支的注释（SIGPIPE + pipefail 的竞态）。
  nm -D "$STAGED_BIN" | grep ' T tcc_new' >/dev/null \
    || { echo "ERROR: tcc_new not exported by $STAGED_BIN" >&2; exit 1; }
  if nm -D "$STAGED_BIN" | grep -E ' T (tinyc_main|main)$' >/dev/null; then
    echo "native: main entry exported"
  else
    echo "WARNING: no main/tinyc_main exported, runCli will be unavailable" >&2
  fi
fi

# ---- 组件切分与 jar 清单（轮 212）：全量暂存切成组件归档到
# components-out（CI 上传、release 发布）；jarroot 只写
# --manifest-only 的清单（全部组合标 component，带 components 节）。
python3 "$ROOT/packaging/components.py" build \
  --root "$FULLSTAGE" --out "$COMPOUT" --version "$DIST_VERSION"
BASE_URL_ARGS=()
[ -n "${TINYC_PACK_BASE_URL:-}" ] && BASE_URL_ARGS=(--base-url "$TINYC_PACK_BASE_URL")
python3 "$ROOT/packaging/components.py" base --manifest-only \
  --full "$FULLSTAGE" --root "$JARROOT" --version "$DIST_VERSION" \
  --index "$COMPOUT/components-index.json" ${BASE_URL_ARGS[@]+"${BASE_URL_ARGS[@]}"}

cat > "$JARROOT/tinyc-native.properties" <<EOF
version=$VERSION
distribution=$DIST_VERSION
EOF

# ---- 编译 Java 并打包 ----
mkdir -p "$BUILD/classes"
find src/main/java -name '*.java' | sort > "$BUILD/sources.txt"
"$JAVAC" -d "$BUILD/classes" @"$BUILD/sources.txt"
cp -r "$JARROOT/." "$BUILD/classes/"

cat > "$BUILD/manifest.mf" <<EOF
Implementation-Title: tinyc-java
Implementation-Version: $VERSION
EOF
"$JAR" --create --file "$DIST/tinyc.jar" --manifest "$BUILD/manifest.mf" -C "$BUILD/classes" .

# ---- 测试类与开发模式 staging（原生文件 + 运行时同目录） ----
mkdir -p "$BUILD/test-classes" "$BUILD/test-runtime"
"$JAVAC" -cp "$DIST/tinyc.jar" -d "$BUILD/test-classes" $(find src/test/java -name '*.java' | sort)
cp "$STAGED_BIN" "$BUILD/test-runtime/$NATIVE_NAME"
if [ "$HOST_TRIPLE" = "x86_64-w64-mingw32" ]; then
  # PE 形态与 dist 的 bin/ 同构：可执行文件在根下，支持文件在 lib/，
  # 头文件在 include/（含 winapi/）——libtcc 的 PE 搜索路径是
  # {B}/lib 与 {B}/include、{B}/include/winapi，{B} 就是
  # test-runtime 本身。源数据是 sysroot 里 lib/tcc/win32 的
  # lib 与 include 两棵子树。
  mkdir -p "$BUILD/test-runtime/lib" "$BUILD/test-runtime/include"
  cp -r "$FULLSTAGE/sysroot/$HOST_TRIPLE/lib/tcc/win32/lib/." "$BUILD/test-runtime/lib/"
  cp -r "$FULLSTAGE/sysroot/$HOST_TRIPLE/lib/tcc/win32/include/." "$BUILD/test-runtime/include/"
else
  # 整个 lib/tcc 目录平铺进 test-runtime：除 libtcc1.a 与 include 外，
  # -run 需要的 runmain.o 等辅助目标文件也在其中
  cp -r "$FULLSTAGE/sysroot/$HOST_TRIPLE/lib/tcc/." "$BUILD/test-runtime/"
fi

echo "built: $PWD/$DIST/tinyc.jar (version $VERSION, host $HOST_TRIPLE)"
