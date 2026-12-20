#!/usr/bin/env bash
set -euo pipefail

# Build upstream GNU glibc 2.39 + compiler dependencies + native MC68060 GNU toolchain
# into build/m68k-sysroot from original official upstream source tarballs.
# Usage:
#   build_gnu_sysroot.sh --glibc-only   (Phase D: glibc 2.39 + Linux UAPI headers)
#   build_gnu_sysroot.sh --all          (Phase D + E: full toolchain + bash/make/coreutils)

MODE="${1:---all}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
SYSROOT="${REPO_ROOT}/build/m68k-sysroot"
SRC_DIR="/tmp/gnu_src"
BLD_DIR="/tmp/gnu_bld"
JOBS="$(nproc)"
if [ "${JOBS}" -gt 4 ]; then JOBS=4; fi

mkdir -p "${SYSROOT}" "${SRC_DIR}" "${BLD_DIR}"

HOST_TRIPLET="m68k-linux-gnu"
BUILD_TRIPLET="x86_64-linux-gnu"
CROSS_CC="m68k-linux-gnu-gcc -m68060 -U_TIME_BITS -U_FILE_OFFSET_BITS -U_FORTIFY_SOURCE"
CROSS_CXX="m68k-linux-gnu-g++ -m68060 -U_TIME_BITS -U_FILE_OFFSET_BITS -U_FORTIFY_SOURCE"
SYS_CC="${CROSS_CC} --sysroot=${SYSROOT}"
SYS_CXX="${CROSS_CXX} --sysroot=${SYSROOT}"
SYS_CFLAGS="-m68060 -O2 -g0 --sysroot=${SYSROOT}"
SYS_LDFLAGS="--sysroot=${SYSROOT}"

download_and_extract() {
    local name="$1"
    local url="$2"
    local tarball="${SRC_DIR}/$(basename "${url}")"
    if [ ! -f "${tarball}" ]; then
        echo "[FETCH] ${url}"
        curl -fL --retry 3 --retry-delay 2 -o "${tarball}.part" "${url}"
        mv "${tarball}.part" "${tarball}"
    fi
    if [ ! -d "${SRC_DIR}/${name}" ]; then
        echo "[EXTRACT] ${tarball}"
        case "${tarball}" in
            *.tar.xz)  tar -xJf "${tarball}" -C "${SRC_DIR}" ;;
            *.tar.bz2) tar -xjf "${tarball}" -C "${SRC_DIR}" ;;
            *.tar.gz)  tar -xzf "${tarball}" -C "${SRC_DIR}" ;;
        esac
    fi
}

# 1. Linux m68k UAPI headers
if [ ! -f "${SYSROOT}/.stamp_headers" ]; then
    echo "=== [1/11] Staging Linux m68k UAPI headers ==="
    mkdir -p "${SYSROOT}/usr/include" "${SYSROOT}/lib" "${SYSROOT}/usr/lib" "${SYSROOT}/bin" "${SYSROOT}/usr/bin"
    cp -a /usr/m68k-linux-gnu/include/linux "${SYSROOT}/usr/include/"
    cp -a /usr/m68k-linux-gnu/include/asm "${SYSROOT}/usr/include/"
    cp -a /usr/m68k-linux-gnu/include/asm-generic "${SYSROOT}/usr/include/"
    touch "${SYSROOT}/.stamp_headers"
fi

# 2. Upstream GNU glibc 2.39
if [ ! -f "${SYSROOT}/.stamp_glibc" ]; then
    echo "=== [2/11] Building upstream GNU glibc 2.39 (MC68060) ==="
    download_and_extract "glibc-2.39" "https://ftp.gnu.org/gnu/glibc/glibc-2.39.tar.xz"
    rm -rf "${BLD_DIR}/glibc-2.39"
    mkdir -p "${BLD_DIR}/glibc-2.39"
    (
        cd "${BLD_DIR}/glibc-2.39"
        CC="${CROSS_CC}" \
        CXX="${CROSS_CXX}" \
        CFLAGS="-O2 -g0" \
        CXXFLAGS="-O2 -g0" \
        "${SRC_DIR}/glibc-2.39/configure" \
            --build="${BUILD_TRIPLET}" \
            --host="${HOST_TRIPLET}" \
            --prefix=/usr \
            --with-headers="${SYSROOT}/usr/include" \
            --enable-kernel=4.19 \
            --disable-werror \
            --disable-nscd \
            --disable-profile \
            --disable-build-nscd
        make -j"${JOBS}"
        make install install_root="${SYSROOT}"
    )
    # Normalize dynamic linker/library paths for /lib/ld.so.1 & --sysroot
    for f in ld.so.1 libc.so.6 libm.so.6 libpthread.so.0 libdl.so.2 librt.so.1 libresolv.so.2 libnsl.so.1; do
        if [ ! -e "${SYSROOT}/lib/${f}" ] && [ -e "${SYSROOT}/usr/lib/${f}" ]; then
            cp -a "${SYSROOT}/usr/lib/${f}" "${SYSROOT}/lib/${f}"
        fi
        if [ ! -e "${SYSROOT}/lib/${f}" ] && [ -e "${SYSROOT}/lib/m68k-linux-gnu/${f}" ]; then
            cp -a "${SYSROOT}/lib/m68k-linux-gnu/${f}" "${SYSROOT}/lib/${f}"
        fi
    done
    # Ensure libc.so and libm.so scripts resolve inside sysroot
    for s in "${SYSROOT}/usr/lib/libc.so" "${SYSROOT}/usr/lib/libm.so"; do
        if [ -f "${s}" ]; then
            echo "[INFO] linker script ${s}:"
            cat "${s}"
        fi
    done
    # Strip runtime libs cleanly (keep .o and .a unstripped!)
    m68k-linux-gnu-strip --strip-unneeded "${SYSROOT}/lib/"*.so* 2>/dev/null || true
    touch "${SYSROOT}/.stamp_glibc"
    echo "[OK] glibc 2.39 installed into ${SYSROOT}"
    ls -lh "${SYSROOT}/lib/ld.so.1" "${SYSROOT}/lib/libc.so.6" "${SYSROOT}/lib/libm.so.6"
fi

if [ "${MODE}" = "--glibc-only" ]; then
    echo "Done (--glibc-only)."
    exit 0
fi

# 3. zlib 1.3.1
if [ ! -f "${SYSROOT}/.stamp_zlib" ]; then
    echo "=== [3/11] Building zlib 1.3.1 (MC68060) ==="
    download_and_extract "zlib-1.3.1" "https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz"
    rm -rf "${BLD_DIR}/zlib-1.3.1"
    cp -a "${SRC_DIR}/zlib-1.3.1" "${BLD_DIR}/zlib-1.3.1"
    (
        cd "${BLD_DIR}/zlib-1.3.1"
        CHOST="${HOST_TRIPLET}" \
        CC="${SYS_CC}" \
        AR="m68k-linux-gnu-ar" \
        RANLIB="m68k-linux-gnu-ranlib" \
        CFLAGS="-m68060 -O2" \
        ./configure --prefix=/usr --static
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    touch "${SYSROOT}/.stamp_zlib"
fi

# 4. GNU GMP 6.3.0
if [ ! -f "${SYSROOT}/.stamp_gmp" ]; then
    echo "=== [4/11] Building GNU GMP 6.3.0 (MC68060) ==="
    download_and_extract "gmp-6.3.0" "https://ftp.gnu.org/gnu/gmp/gmp-6.3.0.tar.xz"
    rm -rf "${BLD_DIR}/gmp-6.3.0"
    mkdir -p "${BLD_DIR}/gmp-6.3.0"
    (
        cd "${BLD_DIR}/gmp-6.3.0"
        PKG_CONFIG=false \
        CC="${SYS_CC}" CXX="${SYS_CXX}" \
        CFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        "${SRC_DIR}/gmp-6.3.0/configure" \
            --build="${BUILD_TRIPLET}" --host="${HOST_TRIPLET}" \
            --prefix=/usr --disable-shared --enable-static --disable-assembly
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    rm -f "${SYSROOT}/usr/lib/libgmp.la"
    touch "${SYSROOT}/.stamp_gmp"
fi

# 5. GNU MPFR 4.2.1
if [ ! -f "${SYSROOT}/.stamp_mpfr" ]; then
    echo "=== [5/11] Building GNU MPFR 4.2.1 (MC68060) ==="
    download_and_extract "mpfr-4.2.1" "https://ftp.gnu.org/gnu/mpfr/mpfr-4.2.1.tar.xz"
    rm -rf "${BLD_DIR}/mpfr-4.2.1"
    mkdir -p "${BLD_DIR}/mpfr-4.2.1"
    (
        cd "${BLD_DIR}/mpfr-4.2.1"
        PKG_CONFIG=false \
        CC="${SYS_CC}" CXX="${SYS_CXX}" \
        CFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        "${SRC_DIR}/mpfr-4.2.1/configure" \
            --build="${BUILD_TRIPLET}" --host="${HOST_TRIPLET}" \
            --prefix=/usr --with-gmp="${SYSROOT}/usr" \
            --disable-shared --enable-static
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    rm -f "${SYSROOT}/usr/lib/libmpfr.la"
    touch "${SYSROOT}/.stamp_mpfr"
fi

# 6. GNU MPC 1.3.1
if [ ! -f "${SYSROOT}/.stamp_mpc" ]; then
    echo "=== [6/11] Building GNU MPC 1.3.1 (MC68060) ==="
    rm -f "${SYSROOT}/usr/lib/"*.la
    download_and_extract "mpc-1.3.1" "https://ftp.gnu.org/gnu/mpc/mpc-1.3.1.tar.gz"
    rm -rf "${BLD_DIR}/mpc-1.3.1"
    mkdir -p "${BLD_DIR}/mpc-1.3.1"
    (
        cd "${BLD_DIR}/mpc-1.3.1"
        PKG_CONFIG=false \
        CC="${SYS_CC}" CXX="${SYS_CXX}" \
        CFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        "${SRC_DIR}/mpc-1.3.1/configure" \
            --build="${BUILD_TRIPLET}" --host="${HOST_TRIPLET}" \
            --prefix=/usr --with-gmp="${SYSROOT}/usr" --with-mpfr="${SYSROOT}/usr" \
            --disable-shared --enable-static
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    rm -f "${SYSROOT}/usr/lib/libmpc.la"
    touch "${SYSROOT}/.stamp_mpc"
fi

# 7. ISL 0.24
if [ ! -f "${SYSROOT}/.stamp_isl" ]; then
    echo "=== [7/11] Building ISL 0.24 (MC68060) ==="
    download_and_extract "isl-0.24" "https://gcc.gnu.org/pub/gcc/infrastructure/isl-0.24.tar.bz2"
    rm -rf "${BLD_DIR}/isl-0.24"
    mkdir -p "${BLD_DIR}/isl-0.24"
    (
        cd "${BLD_DIR}/isl-0.24"
        PKG_CONFIG=false \
        CC="${SYS_CC}" CXX="${SYS_CXX}" \
        CFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        "${SRC_DIR}/isl-0.24/configure" \
            --build="${BUILD_TRIPLET}" --host="${HOST_TRIPLET}" \
            --prefix=/usr --with-gmp-prefix="${SYSROOT}/usr" \
            --disable-shared --enable-static
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    rm -f "${SYSROOT}/usr/lib/libisl.la"
    touch "${SYSROOT}/.stamp_isl"
fi

# 8. GNU Binutils 2.42 (native m68k -> m68k)
if [ ! -f "${SYSROOT}/.stamp_binutils" ]; then
    echo "=== [8/11] Building GNU Binutils 2.42 (native MC68060) ==="
    download_and_extract "binutils-2.42" "https://ftp.gnu.org/gnu/binutils/binutils-2.42.tar.xz"
    rm -rf "${BLD_DIR}/binutils-2.42"
    mkdir -p "${BLD_DIR}/binutils-2.42"
    (
        cd "${BLD_DIR}/binutils-2.42"
        PKG_CONFIG=false \
        CC="${SYS_CC}" CXX="${SYS_CXX}" \
        CFLAGS="${SYS_CFLAGS}" CXXFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        "${SRC_DIR}/binutils-2.42/configure" \
            --build="${BUILD_TRIPLET}" \
            --host="${HOST_TRIPLET}" \
            --target="${HOST_TRIPLET}" \
            --prefix=/usr \
            --with-sysroot=/ \
            --with-build-sysroot="${SYSROOT}" \
            --disable-nls \
            --disable-werror \
            --disable-gprofng \
            --disable-gdb \
            --disable-sim \
            --without-zstd
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    touch "${SYSROOT}/.stamp_binutils"
fi

# 9. GNU GCC 13.3.0 (native m68k C + C++ + libgcc_s + libstdc++)
if [ ! -f "${SYSROOT}/.stamp_gcc" ]; then
    echo "=== [9/11] Building GNU GCC 13.3.0 (native MC68060 C/C++) ==="
    download_and_extract "gcc-13.3.0" "https://ftp.gnu.org/gnu/gcc/gcc-13.3.0/gcc-13.3.0.tar.xz"
    rm -rf "${BLD_DIR}/gcc-13.3.0"
    mkdir -p "${BLD_DIR}/gcc-13.3.0"
    (
        cd "${BLD_DIR}/gcc-13.3.0"
        PKG_CONFIG=false \
        CC_FOR_BUILD="gcc" CXX_FOR_BUILD="g++" \
        CFLAGS_FOR_BUILD="-O2" CXXFLAGS_FOR_BUILD="-O2" LDFLAGS_FOR_BUILD="" \
        CC="${SYS_CC}" CXX="${SYS_CXX}" \
        AR="m68k-linux-gnu-ar" RANLIB="m68k-linux-gnu-ranlib" \
        CFLAGS="-O2 -g0" CXXFLAGS="-O2 -g0" LDFLAGS="" \
        CC_FOR_TARGET="${SYS_CC}" CXX_FOR_TARGET="${SYS_CXX}" \
        CFLAGS_FOR_TARGET="-m68060 -O2 -g0" CXXFLAGS_FOR_TARGET="-m68060 -O2 -g0" LDFLAGS_FOR_TARGET="--sysroot=${SYSROOT}" \
        AR_FOR_TARGET="m68k-linux-gnu-ar" \
        AS_FOR_TARGET="m68k-linux-gnu-as" \
        LD_FOR_TARGET="m68k-linux-gnu-ld" \
        RANLIB_FOR_TARGET="m68k-linux-gnu-ranlib" \
        STRIP_FOR_TARGET="m68k-linux-gnu-strip" \
        "${SRC_DIR}/gcc-13.3.0/configure" \
            --build="${BUILD_TRIPLET}" \
            --host="${HOST_TRIPLET}" \
            --target="${HOST_TRIPLET}" \
            --prefix=/usr \
            --with-sysroot=/ \
            --with-build-sysroot="${SYSROOT}" \
            --with-native-system-header-dir=/usr/include \
            --enable-languages=c,c++ \
            --with-cpu=68060 \
            --with-gmp="${SYSROOT}/usr" \
            --with-mpfr="${SYSROOT}/usr" \
            --with-mpc="${SYSROOT}/usr" \
            --with-isl="${SYSROOT}/usr" \
            --with-system-zlib \
            --without-zstd \
            --disable-multilib \
            --disable-nls \
            --disable-bootstrap \
            --disable-libsanitizer \
            --disable-libquadmath \
            --disable-libvtv \
            --disable-libgomp \
            --disable-libitm \
            --disable-libstdcxx-pch \
            --disable-libssp \
            --enable-shared \
            --enable-threads=posix \
            --disable-werror
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    ln -sf gcc "${SYSROOT}/usr/bin/cc"
    # Ensure runtime shared libs are reachable in /lib as well as /usr/lib
    for d in "${SYSROOT}/usr/lib" "${SYSROOT}/usr/m68k-linux-gnu/lib"; do
        for l in "${d}/libgcc_s.so"* "${d}/libstdc++.so"*; do
            if [ -e "${l}" ]; then
                cp -a "${l}" "${SYSROOT}/lib/"
            fi
        done
    done
    touch "${SYSROOT}/.stamp_gcc"
fi

# 10. GNU Make 4.4.1
if [ ! -f "${SYSROOT}/.stamp_make" ]; then
    echo "=== [10/11] Building GNU Make 4.4.1 (MC68060) ==="
    download_and_extract "make-4.4.1" "https://ftp.gnu.org/gnu/make/make-4.4.1.tar.gz"
    rm -rf "${BLD_DIR}/make-4.4.1"
    mkdir -p "${BLD_DIR}/make-4.4.1"
    (
        cd "${BLD_DIR}/make-4.4.1"
        CC="${SYS_CC}" CFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        "${SRC_DIR}/make-4.4.1/configure" \
            --build="${BUILD_TRIPLET}" --host="${HOST_TRIPLET}" \
            --prefix=/usr --disable-nls --without-guile
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    touch "${SYSROOT}/.stamp_make"
fi

# 11. GNU Bash 5.2.21 + GNU Coreutils 9.5
if [ ! -f "${SYSROOT}/.stamp_bash" ]; then
    echo "=== [11a/11] Building GNU Bash 5.2.21 (MC68060) ==="
    download_and_extract "bash-5.2.21" "https://ftp.gnu.org/gnu/bash/bash-5.2.21.tar.gz"
    rm -rf "${BLD_DIR}/bash-5.2.21"
    mkdir -p "${BLD_DIR}/bash-5.2.21"
    (
        cd "${BLD_DIR}/bash-5.2.21"
        CC="${SYS_CC}" CFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        bash_cv_getcwd_malloc=yes \
        "${SRC_DIR}/bash-5.2.21/configure" \
            --build="${BUILD_TRIPLET}" --host="${HOST_TRIPLET}" \
            --prefix=/usr --bindir=/bin --disable-nls --without-bash-malloc
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    ln -sf bash "${SYSROOT}/bin/sh"
    touch "${SYSROOT}/.stamp_bash"
fi

if [ ! -f "${SYSROOT}/.stamp_coreutils" ]; then
    echo "=== [11b/11] Building GNU Coreutils 9.5 (MC68060) ==="
    download_and_extract "coreutils-9.5" "https://ftp.gnu.org/gnu/coreutils/coreutils-9.5.tar.xz"
    rm -rf "${BLD_DIR}/coreutils-9.5"
    mkdir -p "${BLD_DIR}/coreutils-9.5"
    (
        cd "${BLD_DIR}/coreutils-9.5"
        FORCE_UNSAFE_CONFIGURE=1 \
        CC="${SYS_CC}" CFLAGS="${SYS_CFLAGS}" LDFLAGS="${SYS_LDFLAGS}" \
        "${SRC_DIR}/coreutils-9.5/configure" \
            --build="${BUILD_TRIPLET}" --host="${HOST_TRIPLET}" \
            --prefix=/usr --disable-nls --enable-single-binary=symlinks
        make -j"${JOBS}"
        make install DESTDIR="${SYSROOT}"
    )
    touch "${SYSROOT}/.stamp_coreutils"
fi

# Final pruning, stripping, essential gconv/locale, /etc config, and /usr/src/hello sample project
echo "=== Pruning docs/unused locales and stripping executables/.so* (keeping .o/.a intact) ==="
rm -rf "${SYSROOT}/usr/share/man" "${SYSROOT}/usr/share/info" "${SYSROOT}/usr/share/doc" \
       "${SYSROOT}/usr/share/locale" \
       "${SYSROOT}/usr/lib/gcc/m68k-linux-gnu/13.3.0/plugin" 2>/dev/null || true

# Retain only essential gconv modules (UTF-16, UTF-32, ISO8859-1, ISO8859-15, CP1252)
if [ -d "${BLD_DIR}/glibc-2.39/iconvdata" ]; then
    mkdir -p "${SYSROOT}/usr/lib/gconv/gconv-modules.d"
    rm -f "${SYSROOT}/usr/lib/gconv/"*.so 2>/dev/null || true
    for m in UTF-16.so UTF-32.so ISO8859-1.so ISO8859-15.so CP1252.so; do
        [ -f "${BLD_DIR}/glibc-2.39/iconvdata/${m}" ] && cp -f "${BLD_DIR}/glibc-2.39/iconvdata/${m}" "${SYSROOT}/usr/lib/gconv/"
    done
    [ -f "${BLD_DIR}/glibc-2.39/iconvdata/gconv-modules" ] && cp -f "${BLD_DIR}/glibc-2.39/iconvdata/gconv-modules" "${SYSROOT}/usr/lib/gconv/"
    [ -f "${BLD_DIR}/glibc-2.39/iconvdata/gconv-modules.d/gconv-modules-extra.conf" ] && \
        cp -f "${BLD_DIR}/glibc-2.39/iconvdata/gconv-modules.d/gconv-modules-extra.conf" "${SYSROOT}/usr/lib/gconv/gconv-modules.d/"
fi

# Generate big-endian C.utf8 locale for m68k glibc
if command -v localedef >/dev/null 2>&1 && \
   [ -f "${SRC_DIR}/glibc-2.39/localedata/locales/C" ] && \
   [ -f "${SRC_DIR}/glibc-2.39/localedata/charmaps/UTF-8" ]; then
    mkdir -p "${SYSROOT}/usr/lib/locale"
    rm -rf "${SYSROOT}/usr/lib/locale/C.utf8"
    localedef --big-endian --no-archive \
        -i "${SRC_DIR}/glibc-2.39/localedata/locales/C" \
        -f "${SRC_DIR}/glibc-2.39/localedata/charmaps/UTF-8" \
        "${SYSROOT}/usr/lib/locale/C.utf8"
fi

find "${SYSROOT}" -type f \( -perm -0100 -o -name '*.so*' \) | while read -r f; do
    if file -b "${f}" | grep -q "ELF 32-bit MSB"; then
        m68k-linux-gnu-strip --strip-unneeded "${f}" 2>/dev/null || true
    fi
done

mkdir -p "${SYSROOT}/etc" "${SYSROOT}/tmp" "${SYSROOT}/root" "${SYSROOT}/usr/src/hello"
cat > "${SYSROOT}/etc/ld.so.conf" <<'EOF'
/lib
/usr/lib
EOF
cat > "${SYSROOT}/etc/passwd" <<'EOF'
root:x:0:0:root:/root:/bin/bash
EOF
cat > "${SYSROOT}/etc/group" <<'EOF'
root:x:0:
EOF
cat > "${SYSROOT}/etc/hosts" <<'EOF'
127.0.0.1 localhost amiga060
::1 localhost
EOF
cat > "${SYSROOT}/etc/nsswitch.conf" <<'EOF'
passwd: files
group: files
hosts: files dns
services: files
protocols: files
EOF
cat > "${SYSROOT}/etc/services" <<'EOF'
echo		7/tcp
echo		7/udp
ftp-data	20/tcp
ftp		21/tcp
ssh		22/tcp
telnet		23/tcp
smtp		25/tcp
domain		53/tcp
domain		53/udp
http		80/tcp
pop3		110/tcp
ntp		123/udp
imap		143/tcp
https		443/tcp
EOF
cat > "${SYSROOT}/etc/protocols" <<'EOF'
ip	0	IP
icmp	1	ICMP
tcp	6	TCP
udp	17	UDP
ipv6	41	IPv6
icmpv6	58	IPv6-ICMP
EOF
if [ -f /usr/share/zoneinfo/UTC ]; then
    cp -fL /usr/share/zoneinfo/UTC "${SYSROOT}/etc/localtime"
fi
cat > "${SYSROOT}/etc/profile" <<'EOF'
export PATH=/usr/bin:/bin:/sbin:/usr/sbin
export HOME=/root
export TMPDIR=/tmp
export TERM=vt100
export SHELL=/bin/bash
export LC_ALL=C
EOF

cat > "${SYSROOT}/usr/src/hello/hello.c" <<'EOF'
#include <stdio.h>
#include <math.h>
int main(void) {
    printf("Hello from native GCC 13.3.0 on AmigaOS68k MC68060! sqrt(144)=%.1f\n", sqrt(144.0));
    return 0;
}
EOF
cat > "${SYSROOT}/usr/src/hello/hello_cpp.cpp" <<'EOF'
#include <iostream>
#include <vector>
int main() {
    std::vector<int> v = {68, 60, 31};
    std::cout << "Hello from native G++ 13.3.0 on AmigaOS68k! vec=" << v[0] << "-" << v[1] << "-" << v[2] << std::endl;
    return 0;
}
EOF
cat > "${SYSROOT}/usr/src/hello/Makefile" <<'EOF'
all: hello hello_cpp
	./hello
	./hello_cpp
hello: hello.c
	gcc -O2 hello.c -lm -o hello
hello_cpp: hello_cpp.cpp
	g++ -O2 hello_cpp.cpp -o hello_cpp
clean:
	rm -f hello hello_cpp
EOF

echo "=== Sysroot Summary ==="
du -sh "${SYSROOT}"
echo "Total entries (files+dirs+symlinks): $(find "${SYSROOT}" | wc -l)"
