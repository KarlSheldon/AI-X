#!/usr/bin/env bash
set -euo pipefail

# Build upstream C web, TLS, HTTP/2, compression, HTML/CSS, font, image, and scripting
# libraries into build/m68k-sysroot for native MC68060 AmigaOS68k (dynamic glibc, static libs).
#
# Usage:
#   bash posix_gnu/recipes/build_web_sysroot.sh

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
SYSROOT="${REPO_ROOT}/build/m68k-sysroot"
SRC_DIR="/tmp/web_src"
BLD_DIR="/tmp/web_bld"
JOBS="$(nproc)"
if [ "${JOBS}" -gt 4 ]; then JOBS=4; fi

if [ ! -f "${SYSROOT}/lib/libc.so.6" ]; then
    echo "ERROR: ${SYSROOT}/lib/libc.so.6 not found. Run build_gnu_sysroot.sh first." >&2
    exit 1
fi

mkdir -p "${SYSROOT}/usr/lib" "${SYSROOT}/usr/include" "${SYSROOT}/usr/bin" \
         "${SYSROOT}/etc/ssl/certs" "${SYSROOT}/Devs/Certs" "${SRC_DIR}" "${BLD_DIR}"

HOST_TRIPLET="m68k-linux-gnu"
CROSS_CC="m68k-linux-gnu-gcc"
CROSS_CXX="m68k-linux-gnu-g++"
CROSS_AR="m68k-linux-gnu-ar"
CROSS_RANLIB="m68k-linux-gnu-ranlib"
CROSS_STRIP="m68k-linux-gnu-strip"

BASE_FLAGS="-m68060 -O2 -g0 -U_TIME_BITS -U_FILE_OFFSET_BITS -U_FORTIFY_SOURCE"
SYS_LINK="-B${SYSROOT}/usr/lib -L${SYSROOT}/usr/lib -L${SYSROOT}/lib"
SYS_CC="${CROSS_CC} ${BASE_FLAGS} --sysroot=${SYSROOT} ${SYS_LINK} -isystem ${SYSROOT}/usr/include"
SYS_CXX="${CROSS_CXX} ${BASE_FLAGS} --sysroot=${SYSROOT} ${SYS_LINK} -isystem ${SYSROOT}/usr/include"

TOOLCHAIN_CMAKE="${BLD_DIR}/m68k-toolchain.cmake"
cat > "${TOOLCHAIN_CMAKE}" <<EOF
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR m68k)
set(CMAKE_C_COMPILER ${CROSS_CC})
set(CMAKE_CXX_COMPILER ${CROSS_CXX})
set(CMAKE_AR ${CROSS_AR})
set(CMAKE_RANLIB ${CROSS_RANLIB})
set(CMAKE_SYSROOT ${SYSROOT})
set(CMAKE_C_FLAGS_INIT "${BASE_FLAGS} -isystem ${SYSROOT}/usr/include")
set(CMAKE_CXX_FLAGS_INIT "${BASE_FLAGS} -isystem ${SYSROOT}/usr/include")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${SYS_LINK} -Wl,-rpath-link,${SYSROOT}/lib -Wl,-rpath-link,${SYSROOT}/usr/lib")
set(CMAKE_FIND_ROOT_PATH ${SYSROOT} ${SYSROOT}/usr)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
EOF

CMAKE_COMMON=(
    -G Ninja
    -DCMAKE_TOOLCHAIN_FILE="${TOOLCHAIN_CMAKE}"
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_INSTALL_PREFIX=/usr
    -DCMAKE_INSTALL_LIBDIR=lib
)

download_and_extract() {
    local name="$1"
    local url="$2"
    local tarball="${SRC_DIR}/${name}-$(basename "${url}")"
    if [ ! -f "${tarball}" ]; then
        echo "[FETCH] ${url}"
        curl -fL --retry 3 --retry-delay 2 -o "${tarball}.part" "${url}"
        mv "${tarball}.part" "${tarball}"
    fi
    local outdir="${SRC_DIR}/${name}"
    rm -rf "${outdir}"
    mkdir -p "${outdir}"
    echo "[EXTRACT] ${tarball} -> ${outdir}"
    case "${tarball}" in
        *.tar.xz)  tar -xJf "${tarball}" -C "${outdir}" --strip-components=1 ;;
        *.tar.bz2) tar -xjf "${tarball}" -C "${outdir}" --strip-components=1 ;;
        *.tar.gz)  tar -xzf "${tarball}" -C "${outdir}" --strip-components=1 ;;
        *) echo "Unknown tarball format: ${tarball}" >&2; exit 1 ;;
    esac
}

# 1. Network config & Mozilla CA roots
if [ ! -f "${SYSROOT}/.stamp_web_certs" ]; then
    echo "=== [1/14] Network config & Mozilla CA roots ==="
    printf "127.0.0.1 localhost amiga060\n" > "${SYSROOT}/etc/hosts"
    printf "hosts: files dns\n" > "${SYSROOT}/etc/nsswitch.conf"
    cp -f /etc/ssl/certs/ca-certificates.crt "${SYSROOT}/etc/ssl/certs/ca-certificates.crt"
    cp -f /etc/ssl/certs/ca-certificates.crt "${SYSROOT}/Devs/Certs/cacert.pem"
    touch "${SYSROOT}/.stamp_web_certs"
fi

# 2. mbedTLS 3.6.2 (TLS 1.2 + TLS 1.3 + ALPN + SNI + PSA Crypto)
if [ ! -f "${SYSROOT}/.stamp_web_mbedtls" ]; then
    echo "=== [2/14] mbedTLS 3.6.2 ==="
    download_and_extract "mbedtls-3.6.2" "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2"
    rm -rf "${BLD_DIR}/mbedtls"
    cmake -S "${SRC_DIR}/mbedtls-3.6.2" -B "${BLD_DIR}/mbedtls" "${CMAKE_COMMON[@]}" \
        -DENABLE_TESTING=OFF \
        -DENABLE_PROGRAMS=OFF \
        -DUSE_STATIC_MBEDTLS_LIBRARY=ON \
        -DUSE_SHARED_MBEDTLS_LIBRARY=OFF \
        -DMBEDTLS_FATAL_WARNINGS=OFF
    cmake --build "${BLD_DIR}/mbedtls" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/mbedtls"
    rm -rf "${BLD_DIR}/mbedtls" "${SRC_DIR}/mbedtls-3.6.2"
    touch "${SYSROOT}/.stamp_web_mbedtls"
fi

# 3. Brotli 1.1.0
if [ ! -f "${SYSROOT}/.stamp_web_brotli" ]; then
    echo "=== [3/14] Brotli 1.1.0 ==="
    download_and_extract "brotli-1.1.0" "https://github.com/google/brotli/archive/refs/tags/v1.1.0.tar.gz"
    rm -rf "${BLD_DIR}/brotli"
    cmake -S "${SRC_DIR}/brotli-1.1.0" -B "${BLD_DIR}/brotli" "${CMAKE_COMMON[@]}" \
        -DBUILD_SHARED_LIBS=OFF \
        -DBROTLI_DISABLE_TESTS=ON \
        -DCMAKE_C_STANDARD_LIBRARIES="-lm"
    cmake --build "${BLD_DIR}/brotli" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/brotli"
    for b in brotlicommon brotlidec brotlienc; do
        if [ ! -f "${SYSROOT}/usr/lib/lib${b}.a" ] && [ -f "${SYSROOT}/usr/lib/lib${b}-static.a" ]; then
            ln -sf "lib${b}-static.a" "${SYSROOT}/usr/lib/lib${b}.a"
        fi
    done
    "${CROSS_STRIP}" --strip-unneeded "${SYSROOT}/usr/bin/brotli"
    rm -rf "${BLD_DIR}/brotli" "${SRC_DIR}/brotli-1.1.0"
    touch "${SYSROOT}/.stamp_web_brotli"
fi

# 4. nghttp2 1.64.0
if [ ! -f "${SYSROOT}/.stamp_web_nghttp2" ]; then
    echo "=== [4/14] nghttp2 1.64.0 ==="
    download_and_extract "nghttp2-1.64.0" "https://github.com/nghttp2/nghttp2/releases/download/v1.64.0/nghttp2-1.64.0.tar.gz"
    rm -rf "${BLD_DIR}/nghttp2"
    cmake -S "${SRC_DIR}/nghttp2-1.64.0" -B "${BLD_DIR}/nghttp2" "${CMAKE_COMMON[@]}" \
        -DENABLE_LIB_ONLY=ON \
        -DBUILD_STATIC_LIBS=ON \
        -DBUILD_SHARED_LIBS=OFF \
        -DENABLE_DOC=OFF \
        -DWITH_JEMALLOC=OFF \
        -DWITH_LIBXML2=OFF \
        -DWITH_SPDYLAY=OFF
    cmake --build "${BLD_DIR}/nghttp2" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/nghttp2"
    rm -rf "${BLD_DIR}/nghttp2" "${SRC_DIR}/nghttp2-1.64.0"
    touch "${SYSROOT}/.stamp_web_nghttp2"
fi

# 5. libcurl 8.11.1 (mbedTLS + nghttp2 + Brotli + zlib + WebSockets)
if [ ! -f "${SYSROOT}/.stamp_web_curl" ]; then
    echo "=== [5/14] libcurl 8.11.1 ==="
    download_and_extract "curl-8.11.1" "https://github.com/curl/curl/releases/download/curl-8_11_1/curl-8.11.1.tar.gz"
    rm -rf "${BLD_DIR}/curl"
    cmake -S "${SRC_DIR}/curl-8.11.1" -B "${BLD_DIR}/curl" "${CMAKE_COMMON[@]}" \
        -DBUILD_SHARED_LIBS=OFF \
        -DBUILD_STATIC_LIBS=ON \
        -DBUILD_CURL_EXE=ON \
        -DBUILD_TESTING=OFF \
        -DBUILD_LIBCURL_DOCS=OFF \
        -DBUILD_MISC_DOCS=OFF \
        -DCURL_USE_MBEDTLS=ON \
        -DMBEDTLS_INCLUDE_DIR="${SYSROOT}/usr/include" \
        -DMBEDTLS_LIBRARY="${SYSROOT}/usr/lib/libmbedtls.a" \
        -DMBEDX509_LIBRARY="${SYSROOT}/usr/lib/libmbedx509.a" \
        -DMBEDCRYPTO_LIBRARY="${SYSROOT}/usr/lib/libmbedcrypto.a" \
        -DUSE_NGHTTP2=ON \
        -DNGHTTP2_INCLUDE_DIR="${SYSROOT}/usr/include" \
        -DNGHTTP2_LIBRARY="${SYSROOT}/usr/lib/libnghttp2.a" \
        -DCURL_BROTLI=ON \
        -DBROTLI_INCLUDE_DIR="${SYSROOT}/usr/include" \
        -DBROTLIDEC_LIBRARY="${SYSROOT}/usr/lib/libbrotlidec.a" \
        -DBROTLICOMMON_LIBRARY="${SYSROOT}/usr/lib/libbrotlicommon.a" \
        -DCURL_ZLIB=ON \
        -DZLIB_INCLUDE_DIR="${SYSROOT}/usr/include" \
        -DZLIB_LIBRARY="${SYSROOT}/usr/lib/libz.a" \
        -DCURL_ZSTD=OFF \
        -DENABLE_WEBSOCKETS=ON \
        -DENABLE_IPV6=OFF \
        -DCURL_USE_LIBPSL=OFF \
        -DCURL_USE_LIBIDN2=OFF \
        -DUSE_LIBIDN2=OFF \
        -DCURL_USE_LIBSSH2=OFF \
        -DUSE_LIBRTMP=OFF \
        -DCURL_DISABLE_LDAP=ON \
        -DCURL_DISABLE_LDAPS=ON \
        -DENABLE_THREADED_RESOLVER=OFF \
        -DCURL_CA_BUNDLE=/etc/ssl/certs/ca-certificates.crt \
        -DCURL_CA_PATH=none \
        -DCURL_CA_FALLBACK=OFF \
        -DCMAKE_C_STANDARD_LIBRARIES="-lm -lpthread -ldl -latomic"
    cmake --build "${BLD_DIR}/curl" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/curl"
    "${CROSS_STRIP}" --strip-unneeded "${SYSROOT}/usr/bin/curl"
    rm -rf "${BLD_DIR}/curl" "${SRC_DIR}/curl-8.11.1"
    touch "${SYSROOT}/.stamp_web_curl"
fi

# 6. Lexbor 2.4.0 (HTML5 + CSS3 engine)
if [ ! -f "${SYSROOT}/.stamp_web_lexbor" ]; then
    echo "=== [6/14] Lexbor 2.4.0 ==="
    download_and_extract "lexbor-2.4.0" "https://github.com/lexbor/lexbor/archive/refs/tags/v2.4.0.tar.gz"
    rm -rf "${BLD_DIR}/lexbor"
    cmake -S "${SRC_DIR}/lexbor-2.4.0" -B "${BLD_DIR}/lexbor" "${CMAKE_COMMON[@]}" \
        -DLEXBOR_BUILD_SHARED=OFF \
        -DLEXBOR_BUILD_STATIC=ON \
        -DLEXBOR_BUILD_TESTS=OFF \
        -DLEXBOR_BUILD_EXAMPLES=OFF
    cmake --build "${BLD_DIR}/lexbor" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/lexbor"
    if [ ! -f "${SYSROOT}/usr/lib/liblexbor_static.a" ] && [ -f "${SYSROOT}/usr/lib/liblexbor.a" ]; then
        ln -sf liblexbor.a "${SYSROOT}/usr/lib/liblexbor_static.a"
    fi
    rm -rf "${BLD_DIR}/lexbor" "${SRC_DIR}/lexbor-2.4.0"
    touch "${SYSROOT}/.stamp_web_lexbor"
fi

# 7. libpng 1.6.44
if [ ! -f "${SYSROOT}/.stamp_web_libpng" ]; then
    echo "=== [7/14] libpng 1.6.44 ==="
    download_and_extract "libpng-1.6.44" "https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.44.tar.gz"
    rm -rf "${BLD_DIR}/libpng"
    cmake -S "${SRC_DIR}/libpng-1.6.44" -B "${BLD_DIR}/libpng" "${CMAKE_COMMON[@]}" \
        -DPNG_SHARED=OFF \
        -DPNG_STATIC=ON \
        -DPNG_TESTS=OFF \
        -DPNG_TOOLS=OFF \
        -DPNG_HARDWARE_OPTIMIZATIONS=OFF \
        -DZLIB_INCLUDE_DIR="${SYSROOT}/usr/include" \
        -DZLIB_LIBRARY="${SYSROOT}/usr/lib/libz.a"
    cmake --build "${BLD_DIR}/libpng" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/libpng"
    rm -rf "${BLD_DIR}/libpng" "${SRC_DIR}/libpng-1.6.44"
    touch "${SYSROOT}/.stamp_web_libpng"
fi

# 8. libjpeg-turbo 3.0.4 (portable C, SIMD off)
if [ ! -f "${SYSROOT}/.stamp_web_libjpeg" ]; then
    echo "=== [8/14] libjpeg-turbo 3.0.4 ==="
    download_and_extract "libjpeg-turbo-3.0.4" "https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.0.4/libjpeg-turbo-3.0.4.tar.gz"
    rm -rf "${BLD_DIR}/libjpeg"
    cmake -S "${SRC_DIR}/libjpeg-turbo-3.0.4" -B "${BLD_DIR}/libjpeg" "${CMAKE_COMMON[@]}" \
        -DENABLE_SHARED=OFF \
        -DENABLE_STATIC=ON \
        -DWITH_SIMD=OFF \
        -DWITH_TURBOJPEG=OFF
    cmake --build "${BLD_DIR}/libjpeg" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/libjpeg"
    rm -rf "${BLD_DIR}/libjpeg" "${SRC_DIR}/libjpeg-turbo-3.0.4"
    touch "${SYSROOT}/.stamp_web_libjpeg"
fi

# 9. libwebp 1.4.0
if [ ! -f "${SYSROOT}/.stamp_web_libwebp" ]; then
    echo "=== [9/14] libwebp 1.4.0 ==="
    download_and_extract "libwebp-1.4.0" "https://github.com/webmproject/libwebp/archive/refs/tags/v1.4.0.tar.gz"
    rm -rf "${BLD_DIR}/libwebp"
    cmake -S "${SRC_DIR}/libwebp-1.4.0" -B "${BLD_DIR}/libwebp" "${CMAKE_COMMON[@]}" \
        -DBUILD_SHARED_LIBS=OFF \
        -DWEBP_BUILD_ANIM_UTILS=OFF \
        -DWEBP_BUILD_CWEBP=OFF \
        -DWEBP_BUILD_DWEBP=OFF \
        -DWEBP_BUILD_GIF2WEBP=OFF \
        -DWEBP_BUILD_IMG2WEBP=OFF \
        -DWEBP_BUILD_VWEBP=OFF \
        -DWEBP_BUILD_WEBPINFO=OFF \
        -DWEBP_BUILD_WEBPMUX=OFF \
        -DWEBP_BUILD_EXTRAS=OFF \
        -DWEBP_USE_THREAD=ON
    cmake --build "${BLD_DIR}/libwebp" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/libwebp"
    rm -rf "${BLD_DIR}/libwebp" "${SRC_DIR}/libwebp-1.4.0"
    touch "${SYSROOT}/.stamp_web_libwebp"
fi

# 10. FreeType 2.13.3 (zlib + libpng + Brotli for WOFF2)
if [ ! -f "${SYSROOT}/.stamp_web_freetype" ]; then
    echo "=== [10/14] FreeType 2.13.3 ==="
    download_and_extract "freetype-2.13.3" "https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.gz"
    rm -rf "${BLD_DIR}/freetype"
    cmake -S "${SRC_DIR}/freetype-2.13.3" -B "${BLD_DIR}/freetype" "${CMAKE_COMMON[@]}" \
        -DBUILD_SHARED_LIBS=OFF \
        -DFT_REQUIRE_ZLIB=ON \
        -DZLIB_INCLUDE_DIR="${SYSROOT}/usr/include" \
        -DZLIB_LIBRARY="${SYSROOT}/usr/lib/libz.a" \
        -DFT_REQUIRE_PNG=ON \
        -DPNG_PNG_INCLUDE_DIR="${SYSROOT}/usr/include" \
        -DPNG_LIBRARY="${SYSROOT}/usr/lib/libpng16.a" \
        -DFT_REQUIRE_BROTLI=ON \
        -DBROTLIDEC_INCLUDE_DIRS="${SYSROOT}/usr/include" \
        -DBROTLIDEC_LIBRARIES="${SYSROOT}/usr/lib/libbrotlidec.a;${SYSROOT}/usr/lib/libbrotlicommon.a" \
        -DFT_DISABLE_BZIP2=ON \
        -DFT_DISABLE_HARFBUZZ=ON
    cmake --build "${BLD_DIR}/freetype" -j"${JOBS}"
    DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/freetype"
    rm -rf "${BLD_DIR}/freetype" "${SRC_DIR}/freetype-2.13.3"
    touch "${SYSROOT}/.stamp_web_freetype"
fi

# 11. QuickJS-NG v0.8.0 (ES2023/ES2024 JavaScript engine)
if [ ! -f "${SYSROOT}/.stamp_web_quickjs" ]; then
    echo "=== [11/14] QuickJS-NG v0.8.0 ==="
    download_and_extract "quickjs-ng-0.8.0" "https://github.com/quickjs-ng/quickjs/archive/refs/tags/v0.8.0.tar.gz"
    rm -rf "${BLD_DIR}/quickjs"
    cmake -S "${SRC_DIR}/quickjs-ng-0.8.0" -B "${BLD_DIR}/quickjs" "${CMAKE_COMMON[@]}" \
        -DQJS_BUILD_EXAMPLES=OFF \
        -DBUILD_SHARED_LIBS=OFF \
        -DQJS_ENABLE_ASAN=OFF \
        -DQJS_ENABLE_UBSAN=OFF \
        -DCMAKE_C_STANDARD_LIBRARIES="-latomic -lm -lpthread -ldl"
    cmake --build "${BLD_DIR}/quickjs" -j"${JOBS}"
    # Install libqjs.a, quickjs.h, and stripped /usr/bin/qjs cleanly
    if [ -f "${BLD_DIR}/quickjs/libqjs.a" ]; then
        cp -f "${BLD_DIR}/quickjs/libqjs.a" "${SYSROOT}/usr/lib/libqjs.a"
    else
        DESTDIR="${SYSROOT}" cmake --install "${BLD_DIR}/quickjs"
    fi
    cp -f "${SRC_DIR}/quickjs-ng-0.8.0/quickjs.h" "${SYSROOT}/usr/include/quickjs.h"
    if [ -f "${SRC_DIR}/quickjs-ng-0.8.0/quickjs-libc.h" ]; then
        cp -f "${SRC_DIR}/quickjs-ng-0.8.0/quickjs-libc.h" "${SYSROOT}/usr/include/quickjs-libc.h"
    fi
    if [ -f "${BLD_DIR}/quickjs/qjs" ]; then
        cp -f "${BLD_DIR}/quickjs/qjs" "${SYSROOT}/usr/bin/qjs"
        "${CROSS_STRIP}" --strip-unneeded "${SYSROOT}/usr/bin/qjs"
    fi
    rm -rf "${BLD_DIR}/quickjs" "${SRC_DIR}/quickjs-ng-0.8.0"
    touch "${SYSROOT}/.stamp_web_quickjs"
fi

# 12. Wasm3 v0.5.0 (WebAssembly interpreter, explicit big-endian check)
if [ ! -f "${SYSROOT}/.stamp_web_wasm3" ]; then
    echo "=== [12/14] Wasm3 v0.5.0 ==="
    download_and_extract "wasm3-0.5.0" "https://github.com/wasm3/wasm3/archive/refs/tags/v0.5.0.tar.gz"
    rm -rf "${BLD_DIR}/wasm3"
    mkdir -p "${BLD_DIR}/wasm3" "${SYSROOT}/usr/include/wasm3"
    W3_DEFS="-Dd_m3HasWASI=0 -Dd_m3HasUVWASI=0 -Dd_m3HasMetaWASI=0 -Dd_m3LogOutput=0"
    echo "[INFO] Checking m3_config_platforms.h endianness lines:"
    grep -n -C 2 -i "BIG_ENDIAN\|BYTE_ORDER" "${SRC_DIR}/wasm3-0.5.0/source/m3_config_platforms.h" | head -n 20 || true
    for cf in "${SRC_DIR}/wasm3-0.5.0/source/"*.c; do
        bn="$(basename "${cf}" .c)"
        case "${bn}" in
            m3_api_wasi|m3_api_uvwasi|m3_api_meta_wasi) continue ;;
        esac
        ${SYS_CC} ${W3_DEFS} -I"${SRC_DIR}/wasm3-0.5.0/source" -c "${cf}" -o "${BLD_DIR}/wasm3/${bn}.o"
    done
    "${CROSS_AR}" rcs "${SYSROOT}/usr/lib/libm3.a" "${BLD_DIR}/wasm3/"*.o
    cp -f "${SRC_DIR}/wasm3-0.5.0/source/"*.h "${SYSROOT}/usr/include/wasm3/"
    cat > "${BLD_DIR}/wasm3/wasi_stub.c" <<'WEOF'
#include "m3_api_wasi.h"
static m3_wasi_context_t g_wasi_stub_ctx;
M3Result m3_LinkWASI(IM3Module io_module) { (void)io_module; return m3Err_none; }
m3_wasi_context_t *m3_GetWasiContext(void) { return &g_wasi_stub_ctx; }
WEOF
    ${SYS_CC} ${W3_DEFS} -I"${SRC_DIR}/wasm3-0.5.0/source" \
        "${SRC_DIR}/wasm3-0.5.0/platforms/app/main.c" \
        "${BLD_DIR}/wasm3/wasi_stub.c" \
        "${SYSROOT}/usr/lib/libm3.a" -lm -o "${SYSROOT}/usr/bin/wasm3"
    "${CROSS_STRIP}" --strip-unneeded "${SYSROOT}/usr/bin/wasm3"
    rm -rf "${BLD_DIR}/wasm3" "${SRC_DIR}/wasm3-0.5.0"
    touch "${SYSROOT}/.stamp_web_wasm3"
fi

# 13. Lua 5.4.7
if [ ! -f "${SYSROOT}/.stamp_web_lua" ]; then
    echo "=== [13/14] Lua 5.4.7 ==="
    download_and_extract "lua-5.4.7" "https://www.lua.org/ftp/lua-5.4.7.tar.gz"
    (
        cd "${SRC_DIR}/lua-5.4.7/src"
        make -j"${JOBS}" liblua.a \
            CC="${SYS_CC}" \
            AR="${CROSS_AR} rcu" \
            RANLIB="${CROSS_RANLIB}" \
            MYCFLAGS="-DLUA_USE_POSIX"
        ${SYS_CC} -DLUA_USE_POSIX lua.c liblua.a -lm -ldl -o lua
        ${SYS_CC} -DLUA_USE_POSIX luac.c liblua.a -lm -ldl -o luac
        cp -f liblua.a "${SYSROOT}/usr/lib/liblua.a"
        cp -f lua.h luaconf.h lualib.h lauxlib.h "${SYSROOT}/usr/include/"
        cp -f lua luac "${SYSROOT}/usr/bin/"
        "${CROSS_STRIP}" --strip-unneeded "${SYSROOT}/usr/bin/lua" "${SYSROOT}/usr/bin/luac"
    )
    rm -rf "${SRC_DIR}/lua-5.4.7"
    touch "${SYSROOT}/.stamp_web_lua"
fi

# 14. NanoSVG headers
if [ ! -f "${SYSROOT}/.stamp_web_nanosvg" ]; then
    echo "=== [14/14] NanoSVG ==="
    mkdir -p "${SYSROOT}/usr/include/nanosvg"
    curl -fL --retry 3 -o "${SYSROOT}/usr/include/nanosvg/nanosvg.h" \
        "https://raw.githubusercontent.com/memononen/nanosvg/master/src/nanosvg.h"
    curl -fL --retry 3 -o "${SYSROOT}/usr/include/nanosvg/nanosvgrast.h" \
        "https://raw.githubusercontent.com/memononen/nanosvg/master/src/nanosvgrast.h"
    touch "${SYSROOT}/.stamp_web_nanosvg"
fi

rm -rf "${BLD_DIR}" "${SRC_DIR}"
echo "=== [OK] Wave C Web & Scripting Sysroot Complete ==="
ls -lh "${SYSROOT}/usr/lib/"lib{mbedtls,mbedx509,mbedcrypto,brotlicommon,brotlidec,brotlienc,nghttp2,curl,lexbor_static,png16,jpeg,webp,sharpyuv,freetype,qjs,m3,lua}.a
file "${SYSROOT}/usr/bin/"{brotli,curl,qjs,wasm3,lua,luac}
df -h /
