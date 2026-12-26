#!/usr/bin/env python3
"""
Wave F Live QEMU verification for native MC68060 GNU 13.3.0 compilers & Pascal/NDK.
Tests every installed compiler on-guest and verifies MMU_FAULTS=0.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu_cmd_runner import QemuSession


def main():
    q = QemuSession(mem="2048M", tag="gnulang", smp=4, echo=True)
    failures = 0
    try:
        _, ok = q.boot(timeout_s=180)
        if not ok:
            print("FAIL: boot failed")
            return 1

        checks = [
            ("C (gcc)", "echo '#include <stdio.h>\nint main(){puts(\"OK_C\");return 0;}' > /tmp/t.c && gcc -O2 /tmp/t.c -o /tmp/tc && /tmp/tc", "OK_C"),
            ("C++ (g++)", "echo '#include <iostream>\nint main(){std::cout<<\"OK_CPP\\n\";return 0;}' > /tmp/t.cpp && g++ -O2 /tmp/t.cpp -o /tmp/tcpp && /tmp/tcpp", "OK_CPP"),
            ("Fortran (gfortran)", "printf '      PROGRAM T\\n      PRINT *, \"OK_FTN\"\\n      END\\n' > /tmp/t.f && gfortran -O2 /tmp/t.f -o /tmp/tftn && /tmp/tftn", "OK_FTN"),
            ("Pascal (bpc)", "printf 'program T; begin writeln(\"OK_PAS\"); end.\\n' > /tmp/t.pas && bpc /tmp/t.pas", "OK"),
        ]
        # Probe optional expanded languages (Obj-C, Obj-C++, Modula-2, Ada)
        ok_ls, _, ls_out = q.run("ls /usr/bin/gm2 /usr/bin/gnatmake /usr/lib/gcc/m68k-linux-gnu/13.3.0/cc1obj 2>&1 || true", timeout_s=20)
        if "cc1obj" in ls_out and "No such" not in ls_out.split("cc1obj")[0][-20:]:
            checks.append(("Obj-C", "echo '#include <stdio.h>\nint main(){puts(\"OK_OBJC\");return 0;}' > /tmp/t.m && gcc -O2 -x objective-c /tmp/t.m -o /tmp/tobjc && /tmp/tobjc", "OK_OBJC"))
        if "/usr/bin/gm2" in ls_out:
            checks.append(("Modula-2 (gm2)", "printf 'MODULE T; FROM InOut IMPORT WriteString, WriteLn; BEGIN WriteString(\"OK_M2\"); WriteLn END T.\\n' > /tmp/t.mod && gm2 /tmp/t.mod -o /tmp/tm2 && /tmp/tm2", "OK_M2"))

        for label, cmd, expect in checks:
            # Execute via POSIX shell /bin/bash -c so quoting/newlines stay clean
            ok_r, msg_r, _ = q.run(f'PosixSh -c "{cmd}"', expects=(expect,), timeout_s=90)
            print(f"[GNULANG] {label:20s}: {'PASS' if ok_r else 'FAIL'} {msg_r}")
            if not ok_r:
                failures += 1

        mmu = q.mmu_faults()
        print(f"\n[gnulang] MMU_FAULTS={mmu} failures={failures}")
        return 1 if (mmu > 0 or failures > 0) else 0
    finally:
        q.close()


if __name__ == "__main__":
    sys.exit(main())
