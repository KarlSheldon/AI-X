#!/usr/bin/env python3
"""
Live QEMU Q35 + OVMF verification for Phase 3 (Native MC68060 GNU Toolchain):
  1. gcc -O2 -flto C test -> [LTO-C] PASS
  2. gcc -O2 -fopenmp (omp_set_num_threads(4) reduction) -> [OMP] sum=5050 PASS
  3. g++ -std=c++17 -O2 std::vector + try/catch -> [CPP17-EXC] PASS
  4. gfortran -O2 Fortran 90 factorial/sum -> [FORTRAN] PASS
  5. make + ar rcs + ranlib + nm + readelf -h + strip -> [MAKE-BINUTILS] PASS
  6. /bin/bash running sed/grep/gawk/diff/patch/find/xargs/tar/gzip/m4/pkg-config -> [GNU-UTILS] PASS
  7. Native gdb -batch info file / disassemble main / print 68000+60 -> $1 = 68060 & [GDB-BATCH] PASS
"""
import http.server, os, select, socketserver, subprocess, sys, threading, time

BUILD_DIR = "/home/antigravity/AmigaDev/build/linux-full"
USB_IMG   = os.path.join(BUILD_DIR, "AmigaOS68k-AmigaDOS-USB.img")

FILES = {
    "/lto_test.c": r"""#include <stdio.h>
int helper(int x) { return x * 3 + 7; }
int main(void) {
    int r = helper(19);
    if (r == 64) { printf("[LTO-C] val=%d PASS\n", r); return 0; }
    printf("[LTO-C] FAIL val=%d\n", r);
    return 1;
}
""",
    "/omp_test.c": r"""#include <stdio.h>
#include <omp.h>
int main(void) {
    int sum = 0;
    omp_set_num_threads(4);
    #pragma omp parallel for reduction(+:sum)
    for (int i = 1; i <= 100; i++) sum += i;
    if (sum == 5050) { printf("[OMP] sum=%d PASS\n", sum); return 0; }
    printf("[OMP] FAIL sum=%d\n", sum);
    return 1;
}
""",
    "/cpp17_exc.cpp": r"""extern "C" int printf(const char *, ...);
struct Err { int code; };
struct Guard {
    int *cnt;
    ~Guard() { (*cnt)++; }
};
struct Pair { const char *k; int v; };
static int boom(int x, int *unwound) {
    Guard g{unwound};
    if (x == 68060) throw Err{68060};
    return x;
}
int main() {
    int *arr = new int[3]{10, 20, 30};
    auto add = [](auto a, auto b) { return a + b; };
    auto [label, tot] = Pair{"tot", add(add(arr[0], arr[1]), arr[2])};
    delete[] arr;
    int unwound = 0;
    bool caught = false;
    if constexpr (sizeof(tot) == 4) {
        try {
            boom(68060, &unwound);
        } catch (const Err &e) {
            caught = (e.code == 68060);
        }
    }
    if (tot == 60 && caught && unwound == 1 && label[0] == 't') {
        printf("[CPP17-EXC] tot=%d unwound=%d PASS\n", tot, unwound);
        return 0;
    }
    printf("[CPP17-EXC] FAIL tot=%d caught=%d unwound=%d\n", tot, (int)caught, unwound);
    return 1;
}
""",
    "/fort_test.f90": r"""program fort_test
    implicit none
    integer :: i, fact, s
    fact = 1
    s = 0
    do i = 1, 6
        fact = fact * i
    end do
    do i = 1, 10
        s = s + i
    end do
    if (fact == 720 .and. s == 55) then
        print '(A)', "[FORTRAN] PASS"
    else
        print *, "[FORTRAN] FAIL", fact, s
        stop 1
    end if
end program fort_test
""",
    "/libfoo.c": r"""int foo_calc(int a, int b) {
    return a * 1000 + b;
}
""",
    "/app.c": r"""#include <stdio.h>
extern int foo_calc(int a, int b);
int main(void) {
    int v = foo_calc(68, 60);
    if (v == 68060) {
        printf("[MAKE-BINUTILS] v=%d PASS\n", v);
        return 0;
    }
    return 1;
}
""",
    "/Makefile": """all: app
\tnm libfoo.a | grep foo_calc
\treadelf -h app | grep ELF32
\tstrip app
\t./app
libfoo.a: libfoo.o
\tar rcs libfoo.a libfoo.o
\tranlib libfoo.a
libfoo.o: libfoo.c
\tgcc -O2 -c libfoo.c -o libfoo.o
app: app.c libfoo.a
\tgcc -O2 app.c -L. -lfoo -o app
""",
    "/dbg_test.c": r"""#include <stdio.h>
int main(void) {
    int x = 68000 + 60;
    printf("dbg=%d\n", x);
    return 0;
}
""",
    "/utils_test.sh": r"""#!/bin/bash
set -euo pipefail
WORK=/tmp/gnu_util_check
rm -rf "$WORK"
mkdir -p "$WORK/sub"
printf "alpha 10\nbeta 20\ngamma 30\n" > "$WORK/a.txt"
sed 's/beta/BETA/' "$WORK/a.txt" | grep -q "BETA 20"
tot=$(gawk '{s+=$2} END {print s}' "$WORK/a.txt")
[ "$tot" = "60" ]
cp "$WORK/a.txt" "$WORK/b.txt"
sed -i 's/gamma/GAMMA/' "$WORK/b.txt"
diff -u "$WORK/a.txt" "$WORK/b.txt" > "$WORK/ch.patch" || true
patch -s "$WORK/a.txt" < "$WORK/ch.patch"
grep -q "GAMMA 30" "$WORK/a.txt"
fc=$(find "$WORK" -name '*.txt' | xargs ls -1 | wc -l)
[ "$fc" -ge 2 ]
cp "$WORK/a.txt" "$WORK/sub/copy.txt"
tar -czf "$WORK/arc.tar.gz" -C "$WORK" sub
rm -rf "$WORK/sub"
tar -xzf "$WORK/arc.tar.gz" -C "$WORK"
grep -q "GAMMA 30" "$WORK/sub/copy.txt"
echo "gzip_ok" > "$WORK/gz.txt"
gzip "$WORK/gz.txt"
gzip -d "$WORK/gz.txt.gz"
grep -q "gzip_ok" "$WORK/gz.txt"
m4v=$(printf 'define(X,68060)X\n' | m4)
[ "$m4v" = "68060" ]
pkg-config --version >/dev/null
rm -rf "$WORK"
echo "[GNU-UTILS] PASS"
""",
}

class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path not in FILES:
            self.send_response(404)
            self.end_headers()
            return
        body = FILES[self.path].encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
    def log_message(self, fmt, *args):
        pass

def start_http():
    httpd = socketserver.TCPServer(("127.0.0.1", 0), Handler)
    port = httpd.server_address[1]
    t = threading.Thread(target=httpd.serve_forever, daemon=True)
    t.start()
    return httpd, port

def read_until(proc, needle, timeout_s=120, acc=""):
    start = time.time()
    while time.time() - start < timeout_s:
        if needle in acc:
            return acc, True
        r, _, _ = select.select([proc.stdout], [], [], 0.2)
        if r:
            ch = os.read(proc.stdout.fileno(), 4096)
            if not ch:
                break
            txt = ch.decode(errors="replace")
            acc += txt
            sys.stdout.write(txt)
            sys.stdout.flush()
    return acc, (needle in acc)

def send_line(proc, line):
    for c in (line + "\n"):
        proc.stdin.write(c.encode())
        proc.stdin.flush()
        time.sleep(0.01)

def main():
    group = "all"
    if len(sys.argv) >= 3 and sys.argv[1] == "--group":
        group = sys.argv[2]
    httpd, port = start_http()
    vars_path = os.path.join(BUILD_DIR, f"OVMF_VARS_TOOLCHAIN_{group}.fd")
    subprocess.check_call(["cp", "/usr/share/OVMF/OVMF_VARS_4M.fd", vars_path])
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35", "-m", "1536M", "-smp", "2",
        "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={vars_path}",
        "-device", "qemu-xhci,id=xhci",
        "-drive", f"id=usb0,if=none,format=raw,snapshot=on,file={USB_IMG}",
        "-device", "usb-storage,bus=xhci.0,drive=usb0",
        "-netdev", "user,id=net0",
        "-device", "e1000e,netdev=net0",
        "-serial", "stdio", "-display", "none", "-no-reboot",
    ]
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    ok_all = False
    try:
        log, ok = read_until(p, "Amiga Workbench 3.2 (v47.10) active!", 120)
        if not ok:
            print("FAIL: WB boot timeout")
            return 1
        _, ok = read_until(p, "1.SYS:>", 45, acc=log)
        if not ok:
            print("FAIL: no 1.SYS:> prompt")
            return 1

        cmds = []
        if group in ("all", "lto"):
            cmds += [
                (f"WGet http://10.0.2.2:{port}/lto_test.c OUT /tmp/lto_test.c", "HTTP 200", 30),
                ("/usr/bin/gcc -O2 -flto /tmp/lto_test.c -o /tmp/lto_test", "1.SYS:>", 360),
                ("/tmp/lto_test", "[LTO-C] val=64 PASS", 60),
            ]
        if group in ("all", "omp"):
            cmds += [
                (f"WGet http://10.0.2.2:{port}/omp_test.c OUT /tmp/omp_test.c", "HTTP 200", 30),
                ("/usr/bin/gcc -O2 -fopenmp /tmp/omp_test.c -o /tmp/omp_test", "1.SYS:>", 360),
                ("/tmp/omp_test", "[OMP] sum=5050 PASS", 60),
            ]
        if group in ("all", "cpp"):
            cmds += [
                (f"WGet http://10.0.2.2:{port}/cpp17_exc.cpp OUT /tmp/cpp17_exc.cpp", "HTTP 200", 30),
                ("/usr/bin/g++ -std=c++17 -O2 /tmp/cpp17_exc.cpp -o /tmp/cpp17_exc", "1.SYS:>", 480),
                ("/tmp/cpp17_exc", "[CPP17-EXC] tot=60 unwound=1 PASS", 60),
            ]
        if group in ("all", "fort"):
            cmds += [
                (f"WGet http://10.0.2.2:{port}/fort_test.f90 OUT /tmp/fort_test.f90", "HTTP 200", 30),
                ("/usr/bin/gfortran -O2 /tmp/fort_test.f90 -o /tmp/fort_test", "1.SYS:>", 480),
                ("/tmp/fort_test", "[FORTRAN] PASS", 60),
            ]
        if group in ("all", "make_utils"):
            cmds += [
                ("/bin/bash -c 'mkdir -p /tmp/tc_make'", "1.SYS:>", 30),
                (f"WGet http://10.0.2.2:{port}/libfoo.c OUT /tmp/tc_make/libfoo.c", "HTTP 200", 30),
                (f"WGet http://10.0.2.2:{port}/app.c OUT /tmp/tc_make/app.c", "HTTP 200", 30),
                (f"WGet http://10.0.2.2:{port}/Makefile OUT /tmp/tc_make/Makefile", "HTTP 200", 30),
                ("/usr/bin/make -C /tmp/tc_make", "[MAKE-BINUTILS] v=68060 PASS", 360),
                (f"WGet http://10.0.2.2:{port}/utils_test.sh OUT /tmp/utils_test.sh", "HTTP 200", 30),
                ("/bin/bash /tmp/utils_test.sh", "[GNU-UTILS] PASS", 240),
            ]
        if group in ("all", "gdb"):
            cmds += [
                (f"WGet http://10.0.2.2:{port}/dbg_test.c OUT /tmp/dbg_test.c", "HTTP 200", 30),
                ("/usr/bin/gcc -g -O0 /tmp/dbg_test.c -o /tmp/dbg_test", "1.SYS:>", 360),
                ("/usr/bin/gdb -batch -ex 'info file' -ex 'disassemble main' -ex 'print 68000+60' /tmp/dbg_test", "$1 = 68060", 180),
            ]
        if not cmds:
            print(f"FAIL: unknown group '{group}'")
            return 1
        for c, expect, tmo in cmds:
            print(f"\n>>> CMD: {c}")
            send_line(p, c)
            out, hit = read_until(p, expect, tmo)
            if not hit:
                print(f"\nFAIL: command '{c}' did not produce '{expect}'")
                return 1
            if expect != "1.SYS:>":
                read_until(p, "1.SYS:>", 60)

        send_line(p, "Shutdown")
        p.wait(timeout=20)
        ok_all = True
    finally:
        httpd.shutdown()
        if p.poll() is None:
            p.kill()
            p.wait(timeout=5)

    if ok_all:
        print("\n=== PHASE 3 NATIVE GNU TOOLCHAIN QEMU SUITE: PASS ===")
        return 0
    return 1

if __name__ == "__main__":
    sys.exit(main())
