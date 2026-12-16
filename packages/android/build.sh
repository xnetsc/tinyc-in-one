#!/bin/bash
# Build / verify entry points for the TinyC Android package.
#
#   ./build.sh           full AAR build via Gradle (needs JDK 17,
#                        Android SDK platform 35, and gradle on PATH
#                        or GRADLE_HOME set)
#   ./build.sh native-libs
#                        build the real libtinyc-<target>.so for
#                        arm64-v8a and x86_64, one per compile target
#                        (2 ABIs x 12 targets = 24 files, kernel unity
#                        build + JNI glue + kernel adapter) into
#                        src/main/jniLibs/<abi>/, and stage the
#                        toolchain assets (TCC builtin headers +
#                        libtcc1.a) and the sysroot for all 12 targets
#                        into src/main/assets/.
#                        Needs an NDK (NDK_HOME / ANDROID_NDK_HOME)
#                        and the top-level build.sh dists
#                        (build/dist/<triple>/, all 12) present.
#   ./build.sh jvm-test  JVM-side checks only: compiles all Java sources
#                        against android.jar (from ANDROID_HOME or
#                        ANDROID_JAR), runs the minSdk API-level check
#                        (check_api_level.py: every symbolic reference
#                        of the main sources must resolve against the
#                        minSdk android.jar's surface), generates the
#                        JNI header with javac -h, cross-compiles the
#                        JNI glue for syntax/type checking when an NDK
#                        is present, and runs TinycJvmTest (pure-logic
#                        tests that never call Android APIs at
#                        runtime).
#                        Output is tee'd to test-output.txt.
#
# Environment overrides: JAVA_HOME, ANDROID_HOME (or ANDROID_SDK_ROOT),
# GRADLE, NDK_HOME (or ANDROID_NDK_HOME).

set -e
cd "$(dirname "$0")"

MODE="${1:-aar}"

if [ "$MODE" = "jvm-test" ]; then
    exec > >(tee test-output.txt) 2>&1
    echo "== javac version =="
    javac -version

    OUT=build/jvm-test
    rm -rf "$OUT"
    mkdir -p "$OUT/classes" "$OUT/jni-header"

    ANDROID_JAR="${ANDROID_JAR:-}"
    if [ -z "$ANDROID_JAR" ]; then
        SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
        if [ -n "$SDK" ]; then
            ANDROID_JAR=$(ls "$SDK"/platforms/*/android.jar 2>/dev/null | sort | tail -1)
        fi
    fi
    if [ -z "$ANDROID_JAR" ] || [ ! -f "$ANDROID_JAR" ]; then
        echo "android.jar not found; set ANDROID_JAR or ANDROID_HOME" >&2
        exit 1
    fi
    echo "android.jar: $ANDROID_JAR"

    echo "== compile Java (all main sources, against android.jar) =="
    javac -encoding UTF-8 -cp "$ANDROID_JAR" -d "$OUT/classes" \
        src/main/java/com/tinyc/*.java
    echo "OK"

    echo "== API-level check (main sources vs the minSdk surface) =="
    # The compile above cannot see API-level defects: the
    # compileSdk jar declares every current API, and for java.*
    # the JDK's own classes shadow the device's, so a call that
    # only exists on newer Android versions (InputStream.
    # readAllBytes, java.nio.file.Files, ...) compiles cleanly
    # and dies on a device below that level with
    # NoSuchMethodError - round 221 was exactly that, found by
    # the API 30 emulator. This check compiles the main sources
    # the way the AAR does (source/target 8) and resolves every
    # symbolic reference in the bytecode against the minSdk
    # android.jar's class/member surface (check_api_level.py);
    # anything introduced after minSdk fails here, on the JVM,
    # before a device ever sees it. Runtime-guarded newer calls
    # are not exempt by the guard alone: each must be listed by
    # exact signature in check_api_level.py's ALLOWED_REFS.
    MIN_SDK=$(grep -o 'minSdk [0-9][0-9]*' build.gradle | head -n 1 \
        | sed 's/minSdk //')
    if [ -z "$MIN_SDK" ]; then
        echo "API-level check: minSdk not found in build.gradle" >&2
        exit 1
    fi
    MIN_API_JAR="${ANDROID_JAR_MIN_API:-}"
    if [ -z "$MIN_API_JAR" ]; then
        SDK_DIR="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
        if [ -n "$SDK_DIR" ]; then
            MIN_API_JAR="$SDK_DIR/platforms/android-$MIN_SDK/android.jar"
        fi
    fi
    if [ -z "$MIN_API_JAR" ] || [ ! -f "$MIN_API_JAR" ]; then
        echo "API-level check: the android.jar for API $MIN_SDK (the" >&2
        echo "AAR's minSdk) was not found." >&2
        echo "  expected at: <sdk>/platforms/android-$MIN_SDK/android.jar" >&2
        echo "  looked at:   ${MIN_API_JAR:-<unset: ANDROID_HOME / ANDROID_SDK_ROOT not set>}" >&2
        echo "  install it with: sdkmanager \"platforms;android-$MIN_SDK\"" >&2
        echo "  or set ANDROID_JAR_MIN_API to an android.jar of that API level." >&2
        exit 1
    fi
    echo "minSdk $MIN_SDK, surface jar: $MIN_API_JAR"
    mkdir -p "$OUT/api-level"
    javac -encoding UTF-8 -source 8 -target 8 -cp "$ANDROID_JAR" \
        -d "$OUT/api-level" src/main/java/com/tinyc/*.java
    python3 check_api_level.py "$OUT/api-level" "$MIN_API_JAR" "$MIN_SDK"

    echo "== compile JVM test =="
    javac -encoding UTF-8 -cp "$OUT/classes" -d "$OUT/classes" \
        src/test/java/com/tinyc/TinycJvmTest.java
    echo "OK"

    echo "== run JVM test =="
    java -cp "$OUT/classes:$ANDROID_JAR" com.tinyc.TinycJvmTest

    echo "== javac -h: generate JNI header =="
    javac -encoding UTF-8 -cp "$OUT/classes" -h "$OUT/jni-header" -d "$OUT/classes" \
        src/main/java/com/tinyc/TinycNative.java
    ls -la "$OUT/jni-header"
    grep -c "JNIEXPORT" "$OUT/jni-header/com_tinyc_TinycNative.h" || true

    echo "== check JNI glue implements every generated prototype =="
    MISSING=0
    for sym in $(grep -o 'Java_com_tinyc_TinycNative_[A-Za-z]*' \
            "$OUT/jni-header/com_tinyc_TinycNative.h" | sort -u); do
        if ! grep -q "$sym" src/main/jni/tinyc_jni.c; then
            echo "MISSING in tinyc_jni.c: $sym"
            MISSING=1
        fi
    done
    [ "$MISSING" = "0" ] && echo "all native methods implemented"

    NDK="${NDK_HOME:-${ANDROID_NDK_HOME:-}}"
    if [ -n "$NDK" ] && [ -d "$NDK/toolchains/llvm/prebuilt" ]; then
        echo "== NDK compile-check of JNI glue (arm64-v8a, x86_64) =="
        PREBUILT=$(ls "$NDK/toolchains/llvm/prebuilt" | head -1)
        TC="$NDK/toolchains/llvm/prebuilt/$PREBUILT/bin"
        LIBTCC_H="${LIBTCC_INCLUDE:-../../vendor-tinycc}"
        API=24
        for ABI_TRIPLE in aarch64-linux-android x86_64-linux-android; do
            CC="$TC/$ABI_TRIPLE$API-clang"
            [ -x "$CC" ] || CC="$TC/$ABI_TRIPLE-clang"
            # The pristine vendor libtcc.h has no tcc_set_io /
            # tcc_get_io declarations (the patches add them in the
            # real kernel tree), so this syntax check treats the
            # resulting implicit-function declarations as warnings,
            # not errors; the real build compiles against the
            # patched tree header and keeps them as errors.
            "$CC" -c src/main/jni/tinyc_jni.c \
                -o "$OUT/tinyc_jni-$ABI_TRIPLE.o" \
                -I"$LIBTCC_H" -I../../core -Isrc/main/jni -Wall -Wextra \
                -Wno-error=implicit-function-declaration
            echo "OK $ABI_TRIPLE"
        done
    else
        echo "== NDK not found, skipping JNI glue compile-check =="
    fi

    echo "== jvm-test done =="
    exit 0
fi

if [ "$MODE" = "manual-aar" ]; then
    # Assemble a structurally valid .aar with SDK tools only (javac +
    # aapt2 + zip). Same layout the Gradle build produces; useful where
    # the Gradle daemon cannot run. jniLibs content is whatever is in
    # src/main/jniLibs (placeholders until the kernel build lands).
    SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
    [ -n "$SDK" ] || { echo "ANDROID_HOME not set" >&2; exit 1; }
    ANDROID_JAR=$(ls "$SDK"/platforms/*/android.jar | sort | tail -1)
    AAPT2=$(ls "$SDK"/build-tools/*/aapt2 | sort | tail -1)
    echo "android.jar: $ANDROID_JAR"
    echo "aapt2: $AAPT2"

    WORK=build/manual-aar
    rm -rf "$WORK"
    mkdir -p "$WORK/classes" "$WORK/stage/jni" "$WORK/stage/META-INF/com/android/build/gradle"

    echo "== compile Java =="
    javac -encoding UTF-8 -cp "$ANDROID_JAR" -d "$WORK/classes" \
        src/main/java/com/tinyc/*.java

    echo "== classes.jar =="
    (cd "$WORK/classes" && "$JAVA_HOME/bin/jar" cf ../stage/classes.jar com)

    echo "== binary AndroidManifest.xml + R.txt via aapt2 =="
    # aapt2 wants a package attribute; the shipped manifest omits it
    # (AGP 8 takes it from the namespace), so inject it into a temp copy.
    sed 's|<manifest |<manifest package="com.tinyc" |' \
        src/main/AndroidManifest.xml > "$WORK/AndroidManifest.xml"
    "$AAPT2" link -o "$WORK/lib.ap_" \
        --manifest "$WORK/AndroidManifest.xml" \
        -I "$ANDROID_JAR" \
        --output-text-symbols "$WORK/stage/R.txt"
    (cd "$WORK" && unzip -q -o lib.ap_ AndroidManifest.xml -d stage)

    echo "== aar-metadata.properties =="
    cat > "$WORK/stage/META-INF/com/android/build/gradle/aar-metadata.properties" <<'EOF'
aarFormatVersion=1.0
aarMetadataVersion=1.0
minCompileSdk=35
minCompileSdkExtension=0
minAndroidGradlePluginVersion=8.6.1
coreLibraryDesugaringEnabled=false
EOF

    echo "== assets + jni =="
    cp -r src/main/assets/. "$WORK/stage/assets/"
    for abi in arm64-v8a x86_64; do
        mkdir -p "$WORK/stage/jni/$abi"
        cp -r "src/main/jniLibs/$abi/." "$WORK/stage/jni/$abi/"
    done

    echo "== zip .aar =="
    mkdir -p build/outputs/aar
    # zip -r updates an existing archive in place and never removes
    # entries that are no longer in the source, so an AAR rebuilt
    # after files were deleted (e.g. the jniLibs placeholders
    # native-libs removes) would keep the stale entries. Delete
    # the output first so the archive is exactly the stage dir.
    rm -f build/outputs/aar/tinyc-android-release.aar
    (cd "$WORK/stage" && zip -q -r "$OLDPWD/build/outputs/aar/tinyc-android-release.aar" .)
    unzip -l build/outputs/aar/tinyc-android-release.aar
    echo "AAR: build/outputs/aar/tinyc-android-release.aar"
    exit 0
fi

# ---- native libraries: real libtinyc-<target>.so, 2 ABIs x 12 targets ----
if [ "$MODE" = "native-libs" ]; then
    ROOT=$(cd ../.. && pwd)
    # ASSETS_VERSION lives only in the Java source: the Java side
    # keys its extraction cache on it, and the AAR must carry the
    # value the repository contains. This build reads it (for the
    # closing log line) and never modifies it; capture the file's
    # hash now and assert it is unchanged when the build finishes,
    # so a build that rewrites the source fails here instead of
    # shipping a version the repository does not contain.
    ASSETS_JAVA=src/main/java/com/tinyc/TinycAssets.java
    ASSETS_HASH_BEFORE=$(python3 -c "import hashlib, sys; print(hashlib.sha256(open(sys.argv[1], 'rb').read()).hexdigest())" "$ASSETS_JAVA")
    ASSETS_VERSION=$(python3 -c "import re, sys; m = re.search(r'ASSETS_VERSION = \"(\d+)\"', open(sys.argv[1]).read()); assert m, 'ASSETS_VERSION not found'; print(m.group(1))" "$ASSETS_JAVA")
    # 发行版本（轮 212 组件命名与清单用）：与 npm 主包 package.json
    # 的 version 一致，可由 TINYC_DIST_VERSION 覆盖。
    DIST_VERSION=${TINYC_DIST_VERSION:-$(python3 -c "import json; print(json.load(open('$ROOT/packages/npm/package.json'))['version'])")}
    NDK=${NDK_HOME:-${ANDROID_NDK_HOME:-}}
    if [ -z "$NDK" ] && [ -d "$HOME/workspace/envs/android-toolchain/sdk/ndk" ]; then
        NDK=$HOME/workspace/envs/android-toolchain/sdk/ndk
    fi
    if [ -z "$NDK" ] || [ ! -d "$NDK/toolchains/llvm/prebuilt" ]; then
        echo "Android NDK not found; set NDK_HOME" >&2
        exit 1
    fi
    PREBUILT=$(ls "$NDK/toolchains/llvm/prebuilt" | head -1)
    TC=$NDK/toolchains/llvm/prebuilt/$PREBUILT/bin
    SYSROOT=$NDK/toolchains/llvm/prebuilt/$PREBUILT/sysroot
    API=${TINYC_ANDROID_API:-30}

    # Assemble the patched kernel tree the same way the top-level
    # build.sh does; the .so builds below compile its tcc.c unity
    # file directly and consume only the generated tccdefs_.h from
    # a make run. The wasm32 target's .so needs the wasm backend
    # sources and patches merged into the same tree (the same
    # staging build_wasm32 does). Target content (libtcc1.a,
    # runmain.o, the sysroots) is NOT built here: it is staged
    # from the top-level build's dists below, the single source
    # every host package embeds.
    SRC=build/native-src
    rm -rf "$SRC" build/native-dist
    mkdir -p "$SRC"
    tar cf - --exclude=.git --exclude='*.o' --exclude='./tcc' \
        --exclude='./libtcc.a' --exclude='./libtcc1.a' \
        --exclude='./*-libtcc1.a' --exclude='./*-tcc' \
        --exclude='./c2str.exe' --exclude='./config.h' \
        --exclude='./config.mak' --exclude='./tccdefs_.h' \
        -C "$ROOT/vendor-tinycc" . | tar xf - --no-same-owner -C "$SRC"
    cp "$ROOT/core/tinyc_io.h" "$ROOT/core/tcc_io.c" "$SRC/"
    python3 "$ROOT/patches/apply_patches.py" "$SRC" >/dev/null
    cp "$ROOT/wasm-backend/src/wasm-gen.c" \
       "$ROOT/wasm-backend/src/wasm-link.c" \
       "$ROOT/wasm-backend/src/wasm-int.h" "$SRC/"
    python3 "$ROOT/wasm-backend/patches/apply-patches.py" "$SRC" >/dev/null
    (cd "$SRC" && ./configure --prefix="$PWD/build/native-dist" >/dev/null)
    python3 -c "
import sys
p = sys.argv[1]
t = open(p).read()
old = '|| TCC_TARGET_C67)'
assert old in t, 'TCC_TARGET_C67 guard not found in config.h'
open(p, 'w').write(t.replace(old, '|| TCC_TARGET_C67 || TCC_TARGET_WASM32)', 1))
" "$SRC/config.h"
    (cd "$SRC" && make tccdefs_.h >/dev/null)

    # One .so per (device ABI, compile target): 2 ABIs x 12 targets
    # = 24 files, named libtinyc-<triple with '-' as '_>.so so the
    # Java layer can load exactly the target it was asked for
    # (TinycNative.ensureLoaded). Every .so is a native library for
    # the device ABI that runs on the device; only the compiler
    # target baked into it differs. The JNI glue is
    # target-independent, so the same four sources build all 18.
    #
    # The target defines (TDEF) are the same ones the top-level
    # build.sh passes for that target: -DTCC_TARGET_<arch>, plus
    # -DTCC_TARGET_MACHO for the darwin targets, -DTCC_TARGET_PE
    # for win32, -DTCC_TARGET_WASM32 for wasm32, and
    # -DTARGETOS_ANDROID=1 only for the two android targets (it
    # selects the Android ELF interpreter and library model, which
    # is wrong for any other target). The ELF interpreter is baked
    # only for the android targets, for the same reason: the other
    # targets use TCC's default for their own platform.
    #
    # The baked search paths stay the android-style device paths
    # for every target: {B} is the extracted toolchain directory
    # the Java layer registers at runtime, and the system headers
    # and libraries come from the Java-registered sysroot paths
    # (Tinyc.applySysrootIfNeeded), not from these baked strings.
    # No CONFIG_TCCDIR is baked (unlike the top-level win32 dist,
    # which bakes an absolute build-machine path): libtcc1.a sits
    # at the standard <toolchain>/lib/libtcc1.a location for every
    # target, and the win32 headers reach user programs through
    # the Java-registered sysroot.
    #
    # Link-time note, same as on every other host: linking a
    # hosted executable for a linux-gnu target needs the target's
    # runtime libc.so.6 findable through the baked lib paths, and
    # the device has no glibc runtime. The three linux-gnu targets
    # therefore compile to object and link freestanding programs
    # on the device; the other six link fully (darwin via the
    # bundled .tbd stubs, android via the device's bionic, wasm32
    # needs no libc, win32 via msvcrt.dll).
    rm -f src/main/jniLibs/arm64-v8a/libtinyc*.so \
          src/main/jniLibs/x86_64/libtinyc*.so
    build_so() {
        local abi=$1 triple=$2 tdef=$3 elflib=$4
        # The compiler is selected by the DEVICE ABI, never by the
        # compile target: every .so for one ABI is built by that
        # ABI's NDK clang (the .so runs on the device); only the
        # baked TDEF differs between the 12 targets of one ABI.
        case $abi in
            arm64-v8a) local cc=$TC/aarch64-linux-android$API-clang ;;
            x86_64)    local cc=$TC/x86_64-linux-android$API-clang ;;
            *) echo "unknown ABI: $abi" >&2; exit 1 ;;
        esac
        [ -x "$cc" ] || cc=${cc%$API-clang}-clang
        local soname="libtinyc-${triple//-/_}.so"
        echo "building $soname for $abi ($cc)"
        local clash=$CLASH_X86_64
        [ "$abi" = arm64-v8a ] && clash=$CLASH_ARM64
        # The output directory is not tracked by git (it holds only
        # build products), so it may not exist on a fresh checkout:
        # create it here, before the link writes into it.
        mkdir -p "src/main/jniLibs/$abi"
        # Device-side search paths: {B} is the extracted toolchain
        # directory the Java layer registers at runtime; its lib/
        # holds libtcc1.a, runmain.o and the ELF targets' crt
        # objects (staged below), and the device's own libc.so
        # lives in /system/lib64. The NDK sysroot path is a
        # build-machine path and does not exist on the device, so
        # it is not a library path.
        local elfopt=()
        [ -n "$elflib" ] && elfopt=("-DCONFIG_TCC_ELFINTERP=\"$elflib\"")
        "$cc" -shared -fPIC -O3 -fstack-protector-strong $clash \
            -o "src/main/jniLibs/$abi/$soname" \
            "$SRC/tcc.c" "$SRC/tcc_io.c" \
            src/main/jni/tinyc_jni.c src/main/jni/tinyc_kernel_adapter.c \
            -I"$SRC" -I"$ROOT/core" -Isrc/main/jni \
            $tdef \
            "-DCONFIG_SYSROOT=\"$SYSROOT\"" \
            "-DCONFIG_TCC_CRTPREFIX=\"{B}/lib\"" \
            "-DCONFIG_TCC_LIBPATHS=\"{B}/lib:/system/lib64\"" \
            "-DCONFIG_TCC_SYSINCLUDEPATHS=\"{B}/include:{R}/usr/include:{R}/usr/include/$triple\"" \
            "${elfopt[@]}" \
            -llog -ldl -lm
        file "src/main/jniLibs/$abi/$soname"
    }
    # Stack hardening for the .so bodies, both faces where the
    # ABI's clang takes them. -fstack-protector-strong (on the
    # build_so command line above) is supported for both device
    # ABIs; bionic provides __stack_chk_fail. The clash face is
    # probed per ABI, not assumed: this NDK's clang emits the
    # page-by-page frame probes for x86_64-android but drops
    # the flag for aarch64-android (an "argument unused"
    # warning and no probes in the object), so the probe
    # compiles a trivial file with the flag and keeps it only
    # when the compile succeeds without the compiler reporting
    # the flag dropped. The outcome is echoed once per ABI, so
    # the build log shows which faces each ABI's bodies carry.
    clash_for() {
        local cc=$1 tmp rc out
        [ -x "$cc" ] || cc=${cc%$API-clang}-clang
        tmp=$(mktemp -d)
        printf 'int clash_probe(void) { return 0; }\n' > "$tmp/probe.c"
        out=$("$cc" -O2 -fstack-clash-protection -c "$tmp/probe.c" -o "$tmp/probe.o" 2>&1); rc=$?
        rm -rf "$tmp"
        if [ $rc -ne 0 ]; then echo ""; return; fi
        case $out in
            *"argument unused"*) echo "" ;;
            *) echo "-fstack-clash-protection" ;;
        esac
    }
    CLASH_ARM64=$(clash_for "$TC/aarch64-linux-android$API-clang")
    CLASH_X86_64=$(clash_for "$TC/x86_64-linux-android$API-clang")
    echo "stack clash protection: arm64-v8a '${CLASH_ARM64:-dropped by this clang}' x86_64 '${CLASH_X86_64:-dropped by this clang}'"
    for abi in arm64-v8a x86_64; do
        build_so $abi x86_64-linux-gnu "-DTCC_TARGET_X86_64" ""
        build_so $abi aarch64-linux-gnu "-DTCC_TARGET_ARM64" ""
        build_so $abi riscv64-linux-gnu "-DTCC_TARGET_RISCV64" ""
        build_so $abi x86_64-w64-mingw32 "-DTCC_TARGET_X86_64 -DTCC_TARGET_PE" ""
        build_so $abi aarch64-linux-android "-DTCC_TARGET_ARM64 -DTARGETOS_ANDROID=1" "/system/bin/linker64"
        build_so $abi x86_64-linux-android "-DTCC_TARGET_X86_64 -DTARGETOS_ANDROID=1" "/system/bin/linker64"
        build_so $abi arm64-apple-darwin "-DTCC_TARGET_ARM64 -DTCC_TARGET_MACHO" ""
        build_so $abi x86_64-apple-darwin "-DTCC_TARGET_X86_64 -DTCC_TARGET_MACHO" ""
        build_so $abi wasm32-wasi "-DTCC_TARGET_WASM32" ""
        build_so $abi x86_64-none "-DTCC_TARGET_X86_64 -DTARGETOS_NONE=1" ""
        build_so $abi aarch64-none "-DTCC_TARGET_ARM64 -DTARGETOS_NONE=1" ""
        build_so $abi riscv64-none "-DTCC_TARGET_RISCV64 -DTARGETOS_NONE=1" ""
    done
    rm -f src/main/jniLibs/arm64-v8a/.gitkeep src/main/jniLibs/arm64-v8a/PLACEHOLDER.md \
          src/main/jniLibs/x86_64/.gitkeep src/main/jniLibs/x86_64/PLACEHOLDER.md

    # Stage the toolchain assets from the same tree (the Java
    # side keys its extraction cache on ASSETS_VERSION, which
    # lives in TinycAssets.java and is not changed here).
    ALL_TARGETS="x86_64-linux-gnu aarch64-linux-gnu riscv64-linux-gnu x86_64-w64-mingw32 aarch64-linux-android x86_64-linux-android arm64-apple-darwin x86_64-apple-darwin wasm32-wasi x86_64-none aarch64-none riscv64-none"
    # Manifest assertion: every target's dist must exist and say
    # it is that target. A missing or wrong dist fails the build
    # here, never ships an AAR with a silently empty toolchain or
    # sysroot for that target (the lesson of the once-empty AAR
    # sysroot: any program including a system header fails on the
    # device at its first #include).
    assert_dist() {
        local triple=$1
        local m="$ROOT/build/dist/$triple/manifest.json"
        [ -f "$m" ] || { echo "dist manifest missing for $triple: $m" >&2; echo "run the top-level build.sh first" >&2; exit 1; }
        python3 -c "
import json, sys
m = json.load(open(sys.argv[1]))
assert m.get('target') == sys.argv[2], 'dist manifest target mismatch: %r != %r' % (m.get('target'), sys.argv[2])
" "$m" "$triple" || exit 1
    }
    for triple in $ALL_TARGETS; do assert_dist "$triple"; done
    for triple in $ALL_TARGETS; do
        dst=src/main/assets/toolchain/$triple
        mkdir -p "$dst/include" "$dst/lib"
        cp "$SRC"/include/*.h "$SRC/tcclib.h" "$dst/include/"
        # The kernel tree's include/tccdefs.h carries the
        # wasm32 va_list guard from the merged wasm-backend
        # sources; the single-source copy is the dist's, so
        # overwrite it from there (the wasm32 dist's own copy
        # carries the same guard; the win32 copy lives in its
        # win32 tree).
        if [ "$triple" = x86_64-w64-mingw32 ]; then
            cp "$ROOT/build/dist/$triple/lib/tcc/win32/include/tccdefs.h" \
                "$dst/include/tccdefs.h"
        else
            cp "$ROOT/build/dist/$triple/lib/tcc/include/tccdefs.h" \
                "$dst/include/tccdefs.h"
        fi
        # The none targets' compiler-header set is the dist's,
        # and build_none removes tgmath.h from it (the
        # freestanding set has no math.h/complex.h for it to
        # wrap): the staged copy above comes from the vendor
        # tree, so drop it here too - the AAR's set must equal
        # the single-source content every other host ships.
        case $triple in
            *-none) rm -f "$dst/include/tgmath.h" ;;
        esac
        # One libtcc1.a per target, staged from the top-level
        # dist (the single-source build): the win32 one carries
        # the merged pthread/threads/uchar code, the riscv64 one
        # the compiler-runtime compat object. wasm32 has no
        # libtcc1.a: its runtime helpers are host-provided
        # imports, so there is no archive to stage.
        if [ "$triple" != wasm32-wasi ]; then
            LIBTCC1_REL=$(python3 -c "
import json, sys
print(json.load(open(sys.argv[1]))['libtcc1'])
" "$ROOT/build/dist/$triple/manifest.json")
            cp "$ROOT/build/dist/$triple/$LIBTCC1_REL" \
                "$dst/lib/libtcc1.a"
        fi
        # runmain.o only for the two android targets: it is the
        # entry shim tcc_run loads, and only a program for the
        # device's own platform can run on the device; staged
        # from the same dists.
        case $triple in
            aarch64-linux-android|x86_64-linux-android)
                cp "$ROOT/build/dist/$triple/lib/tcc/runmain.o" \
                    "$dst/lib/runmain.o" ;;
        esac
        # The crt objects tcc_set_output_type looks up for ELF
        # targets (tccelf_add_crtbegin/crtend, searched only in
        # the crt prefix, which the device builds bake as
        # {B}/lib - this toolchain directory). In the dist they
        # live in lib/tcc/libc/, which the sysroot staging below
        # copies to sysroot/lib - a directory the crt search
        # never consults. Stage them next to libtcc1.a, where
        # the device compiler looks: without them, setting an
        # EXE or DLL output type for an android or gnu target
        # fails on the device with "file 'crtbegin_so.o' not
        # found" (resp. crtbegin_dynamic.o / crt1.o) before any
        # compilation happens. The names are exactly the ones
        # tccelf.c requests per target family; a dist missing
        # one fails the cp here, not on a user's device.
        case $triple in
            aarch64-linux-android|x86_64-linux-android)
                for f in crtbegin_dynamic.o crtbegin_so.o \
                         crtend_android.o crtend_so.o; do
                    cp "$ROOT/build/dist/$triple/lib/tcc/libc/$f" \
                        "$dst/lib/$f"
                done
                ;;
            *-linux-gnu)
                for f in crt1.o crti.o crtn.o; do
                    cp "$ROOT/build/dist/$triple/lib/tcc/libc/$f" \
                        "$dst/lib/$f"
                done
                ;;
        esac
        # Target-specific toolchain files from the dist: the darwin
        # .tbd link stubs and the bundled default libraries live in
        # the tccdir's lib/ (the same place the top-level dist puts
        # them), and the win32 tree (headers + .def files) in the
        # tccdir's win32/. The darwin default libraries (the eight
        # archives and their LICENSE files that build_default_libs
        # stages into the dist's lib/) are copied by name, so a dist
        # built without them fails here instead of shipping an AAR
        # whose darwin targets silently lack libraries the other
        # host packages carry.
        case $triple in
            arm64-apple-darwin|x86_64-apple-darwin)
                cp "$ROOT/build/dist/$triple/lib/tcc/lib/"*.tbd "$dst/lib/"
                for f in libcurl.a libpcre2.a libpcre2-posix.a \
                         libmbedtls.a libmbedx509.a libmbedcrypto.a \
                         libpqc.a libtinycoro.a \
                         LICENSE-curl LICENSE-pcre2 LICENSE-mbedtls \
                         LICENSE-pqc; do
                    cp "$ROOT/build/dist/$triple/lib/tcc/lib/$f" "$dst/lib/"
                done
                ;;
            x86_64-w64-mingw32)
                mkdir -p "$dst/win32"
                cp -r "$ROOT/build/dist/$triple/lib/tcc/win32/." "$dst/win32/"
                ;;
            *-none)
                # The none targets' extra link inputs: the
                # platform library and the flat start shim, in
                # the toolchain's lib/ next to libtcc1.a, where
                # the device compiler's crt prefix and library
                # paths ({B}/lib) look for them.
                cp "$ROOT/build/dist/$triple/lib/tcc/libtinycplat.a" \
                    "$dst/lib/libtinycplat.a"
                cp "$ROOT/build/dist/$triple/lib/tcc/flatstart.o" \
                    "$dst/lib/flatstart.o"
                ;;
        esac
        rm -f "$dst/.gitkeep" "$dst/include/.gitkeep" "$dst/lib/.gitkeep"
    done

    # Stage the sysroot for all 12 targets from the top-level
    # build's dists (built by the top-level build.sh before this
    # mode runs in CI; assert_dist above already failed the build
    # if any dist is missing). The device-side compiler reads the
    # system headers and link inputs only from the extracted
    # sysroot (Tinyc.java registers sysrootDir/include and
    # sysrootDir/lib), so an AAR built without this step ships an
    # empty sysroot and any program including a system header fails
    # to compile on the device at its first #include.
    #
    # Per-target sysroot source in the dist (an empty lib means
    # the target has no sysroot lib dir: darwin links the .tbd
    # stubs and bundled default libraries already staged in the
    # toolchain's lib/, and wasm32
    # needs no libc at all):
    #   linux-gnu, android: include-libc -> include, libc -> lib
    #   darwin:             include-libc -> include
    #   win32:              win32/include -> include, win32/lib -> lib
    #   wasm32:             lib/tcc/include -> include
    #   none:               include-libc -> include (the freestanding
    #                       headers; the platform library and the
    #                       flat start shim are toolchain assets)
    for triple in $ALL_TARGETS; do
        case $triple in
            *-linux-gnu|*-linux-android)
                src_inc="$ROOT/build/dist/$triple/lib/tcc/include-libc"
                src_lib="$ROOT/build/dist/$triple/lib/tcc/libc"
                ;;
            *-apple-darwin)
                src_inc="$ROOT/build/dist/$triple/lib/tcc/include-libc"
                src_lib=""
                ;;
            x86_64-w64-mingw32)
                src_inc="$ROOT/build/dist/$triple/lib/tcc/win32/include"
                src_lib="$ROOT/build/dist/$triple/lib/tcc/win32/lib"
                ;;
            wasm32-wasi)
                src_inc="$ROOT/build/dist/$triple/lib/tcc/include"
                src_lib=""
                ;;
            *-none)
                src_inc="$ROOT/build/dist/$triple/lib/tcc/include-libc"
                src_lib=""
                ;;
        esac
        if [ ! -d "$src_inc" ] || { [ -n "$src_lib" ] && [ ! -d "$src_lib" ]; }; then
            echo "dist sysroot missing for $triple: $src_inc" >&2
            echo "run the top-level build.sh first" >&2
            exit 1
        fi
        dst=src/main/assets/sysroot/$triple
        mkdir -p "$dst/include"
        cp -r "$src_inc/." "$dst/include/"
        # The embedder headers (libtcc.h, tinyc_io.h) live at the
        # dist's top-level include/, not in any of the per-family
        # sysroot sources above; every other host package carries
        # them in its sysroot/<target>/include/ (stage_layout.py
        # copies the dist's include/ wholesale). Stage them from
        # the same dist so a guest program can #include <libtcc.h>
        # on the device exactly as on the other hosts; the
        # anti-drift assertion after this loop checks the staged
        # copies against the dist byte for byte.
        cp "$ROOT/build/dist/$triple/include/libtcc.h" \
           "$ROOT/build/dist/$triple/include/tinyc_io.h" \
           "$dst/include/"
        if [ -n "$src_lib" ]; then
            mkdir -p "$dst/lib"
            cp -r "$src_lib/." "$dst/lib/"
            rm -f "$dst/lib/.gitkeep"
        fi
        rm -f "$dst/.gitkeep" "$dst/include/.gitkeep"
    done
    # Anti-drift assertion: the embedder headers staged above
    # must be byte-identical to the single-source dist's. A
    # mismatch (or a dist that lacks them) fails the build here
    # instead of shipping an AAR whose sysroot silently diverges
    # from every other host package's.
    for triple in $ALL_TARGETS; do
        for h in libtcc.h tinyc_io.h; do
            cmp "$ROOT/build/dist/$triple/include/$h" \
                "src/main/assets/sysroot/$triple/include/$h" || {
                echo "embedder header drift for $triple: $h" >&2
                exit 1
            }
        done
    done
    # ---- 轮 212：AAR 收窄到安卓自目标，余下全部切组件 ----
    # 上面的全量暂存是切分的输入：assets 里最终只保留两个安卓
    # 自目标的 toolchain/ 与 sysroot/；jniLibs 每 ABI 只留自目标
    # .so，其余 22 份 .so 切成安卓 compiler 组件（内容为单个 .so
    # 文件，设备侧 System.load 解压出的文件）；12 个目标的
    # sysroot 组件由同一份 dist 单源切出（与 npm/Python 基础包
    # 同源同哈希）。组件清单（只含 components 节）写进 assets，
    # TinycComponents 在设备侧据此按需获取。
    for t in x86_64-linux-gnu aarch64-linux-gnu riscv64-linux-gnu \
             x86_64-w64-mingw32 arm64-apple-darwin x86_64-apple-darwin \
             wasm32-wasi x86_64-none aarch64-none riscv64-none; do
        rm -rf "src/main/assets/toolchain/$t" "src/main/assets/sysroot/$t"
    done
    rm -rf build/full-stage
    mkdir -p build/full-stage
    python3 ../../packaging/stage_layout.py --root build/full-stage \
        --host x86_64-linux-gnu --dist "$ROOT/build/dist" >/dev/null
    python3 ../../packaging/components.py build --root build/full-stage \
        --out build/components-sysroot --version "$DIST_VERSION" >/dev/null
    rm -rf components-out
    mkdir -p components-out
    # sysroot 组件与 svcimg 组件同出 components.py build 的同一
    # 写档路径：服务镜像自轮 213 起是独立组件（tinyc-svcimg-*），
    # 与 sysroot 归档并列拷入 components-out，字节与 npm/Python
    # 侧同名归档逐一相同（同源 dist 字节 + 确定性写档）。
    cp build/components-sysroot/tinyc-sysroot-*.tar.gz \
        build/components-sysroot/tinyc-svcimg-*.tar.gz components-out/
    python3 - "$DIST_VERSION" "$ALL_TARGETS" <<'PYEOF'
import json
import os
import sys

sys.path.insert(0, os.path.join(os.getcwd(), "..", "..", "packaging"))
import components as C

version = sys.argv[1]
targets = sys.argv[2].split()
items = []
for abi, host in (("arm64-v8a", "aarch64-linux-android"),
                  ("x86_64", "x86_64-linux-android")):
    # .so 名是 triple 的正向变换（build_so 里的
    # libtinyc-${triple//-/_}.so）：从规范 triple 列表出发拼回
    # 文件名逐个取，不许对文件名做反向的字符串替换：x86_64
    # 本身带下划线，全局 replace("_", "-") 会把它写成 x86-64，
    # 设备侧按规范 triple 构造的组件名永远查不到（轮 222 实测：
    # x86_64 开头的四个交叉目标在设备上全部报清单缺条目）。
    # 缺任何一份 .so 或有多余 .so 都当场失败，不许静默写出一份
    # 缺条目的清单。
    abi_dir = os.path.join("src/main/jniLibs", abi)
    self_so = "libtinyc-" + host.replace("-", "_") + ".so"
    for target in targets:
        base = "libtinyc-" + target.replace("-", "_") + ".so"
        so_path = os.path.join(abi_dir, base)
        if target == host:
            # 自目标 .so 留在 jniLibs，随包分发
            if not os.path.isfile(so_path):
                sys.exit(f"self-target .so missing: {so_path}")
            continue
        if not os.path.isfile(so_path):
            sys.exit(f"compiler .so missing for target {target}: "
                     f"{so_path}; refusing to write a packaging "
                     f"manifest without comp-{host}-{target}")
        arcname = f"tinyc-comp-{host}-{target}-{version}.tar.gz"
        out = os.path.join("components-out", arcname)
        C.write_archive(out, [(base, so_path, 0o755)])
        items.append({
            "name": f"comp-{host}-{target}", "kind": "compiler",
            "host": host, "target": target, "file": arcname,
            "sha256": C.sha256_file(out), "size": os.path.getsize(out),
        })
        os.remove(so_path)
    leftovers = sorted(f for f in os.listdir(abi_dir)
                       if f.startswith("libtinyc-") and f != self_so)
    if leftovers:
        sys.exit(f"unaccounted .so files in {abi_dir}: {leftovers}; "
                 f"the target list and the built .so set disagree")
with open(os.path.join("components-out", "components-index.json"),
          "w") as f:
    json.dump({"version": version, "items": items}, f,
              indent=2, ensure_ascii=False)
    f.write("\n")
print(f"android compiler components: {len(items)} archives")
PYEOF
    PACK_ARGS=()
    if [ -n "${TINYC_PACK_BASE_URL:-}" ]; then
        PACK_ARGS+=(--base-url "$TINYC_PACK_BASE_URL")
    fi
    python3 ../../packaging/components.py manifest \
        --out src/main/assets/packaging-manifest.json \
        --version "$DIST_VERSION" \
        --index build/components-sysroot/components-index.json \
        --index components-out/components-index.json \
        --hosts aarch64-linux-android,x86_64-linux-android \
        "${PACK_ARGS[@]}"
    ASSETS_HASH_AFTER=$(python3 -c "import hashlib, sys; print(hashlib.sha256(open(sys.argv[1], 'rb').read()).hexdigest())" "$ASSETS_JAVA")
    if [ "$ASSETS_HASH_AFTER" != "$ASSETS_HASH_BEFORE" ]; then
        echo "$ASSETS_JAVA changed during the build; ASSETS_VERSION is maintained in source only" >&2
        exit 1
    fi
    echo "native libs built: 2 self libtinyc .so kept in src/main/jniLibs/{arm64-v8a,x86_64}/; toolchain + sysroot assets staged for the 2 android targets only; cross compilers and sysroots are components in packages/android/components-out; ASSETS_VERSION $ASSETS_VERSION (from $ASSETS_JAVA, unmodified)"
    exit 0
fi

# ---- full AAR build ----
GRADLE_BIN="${GRADLE:-gradle}"
if ! command -v "$GRADLE_BIN" >/dev/null 2>&1; then
    echo "gradle not found on PATH; set GRADLE=/path/to/gradle" >&2
    exit 1
fi
if [ -z "$ANDROID_HOME" ] && [ -z "$ANDROID_SDK_ROOT" ]; then
    echo "ANDROID_HOME / ANDROID_SDK_ROOT not set" >&2
    exit 1
fi
SDK="${ANDROID_HOME:-$ANDROID_SDK_ROOT}"
printf 'sdk.dir=%s\n' "$SDK" > local.properties
"$GRADLE_BIN" assembleRelease
echo "AAR: build/outputs/aar/tinyc-android-release.aar"
