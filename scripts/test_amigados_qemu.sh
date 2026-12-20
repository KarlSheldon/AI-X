#!/usr/bin/env python3
"""
End-to-end live QEMU regression test for Phase 5:
  AmigaDOS 3.1/3.2 commands, variables, backticks, redirection, pipes,
  wildcards, protection bits, Execute scripting (.KEY/.BRA/.KET/.DEF,
  LAB/SKIP BACK, nested IF/ELSE/ENDIF), +s auto-exec, ASK, and FAILAT.
"""
import os, select, shutil, subprocess, sys, time

BUILD_DIR = "/home/antigravity/AmigaDev/build/linux-full"
USB_IMG   = os.path.join(BUILD_DIR, "AmigaOS68k-AmigaDOS-USB.img")
VARS_PATH = os.path.join(BUILD_DIR, "OVMF_VARS_AMIGADOS.fd")

def read_until(proc, needle, timeout_s=45, acc=""):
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
        time.sleep(0.008)

def run_cmd(proc, cmd, expect_all=None, expect_not=None, timeout_s=30, prompt=">"):
    send_line(proc, cmd)
    out, hit = read_until(proc, prompt, timeout_s)
    if not hit:
        print(f"\nFAIL: '{cmd}' timed out waiting for prompt '{prompt}'")
        sys.exit(1)
    body = out.split("\n", 1)[1] if "\n" in out else out
    if expect_all:
        for s in expect_all:
            if s not in body:
                print(f"\nFAIL: '{cmd}' missing expected substring: {s!r}")
                sys.exit(1)
    if expect_not:
        for s in expect_not:
            if s in body:
                print(f"\nFAIL: '{cmd}' unexpectedly contained: {s!r}")
                sys.exit(1)
    return out

def main():
    if not os.path.isfile(USB_IMG):
        print(f"FAIL: missing {USB_IMG}")
        sys.exit(1)
    shutil.copyfile("/usr/share/OVMF/OVMF_VARS_4M.fd", VARS_PATH)
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35", "-m", "1024M", "-smp", "2",
        "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={VARS_PATH}",
        "-device", "qemu-xhci,id=xhci",
        "-drive", f"id=usb0,if=none,format=raw,snapshot=on,file={USB_IMG}",
        "-device", "usb-storage,bus=xhci.0,drive=usb0",
        "-netdev", "user,id=net0",
        "-device", "e1000e,netdev=net0",
        "-serial", "stdio", "-display", "none", "-no-reboot",
    ]
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    try:
        _, ok = read_until(p, "1.SYS:>", 150)
        if not ok:
            print("\nFAIL: timed out waiting for initial 1.SYS:> prompt")
            sys.exit(1)

        # 1. Variables, escapes, Echo NOLINE/FIRST/LEN, backticks
        print("\n=== [1] Variables, Escapes, Echo, Backticks ===")
        run_cmd(p, "Set MYVAR Amiga68k", prompt="1.SYS:>")
        run_cmd(p, "Echo $MYVAR ${MYVAR} $UNDEF_XYZ", ["Amiga68k Amiga68k $UNDEF_XYZ"], prompt="1.SYS:>")
        run_cmd(p, "Echo FIRST=2 LEN=4 AmigaOS", ["miga"], prompt="1.SYS:>")
        run_cmd(p, 'Echo "L1*NL2" NOLINE', ["L1", "L2"], prompt="1.SYS:>")
        run_cmd(p, "Set res `Eval 6 * 7`", prompt="1.SYS:>")
        run_cmd(p, "Get res", ["42"], prompt="1.SYS:>")
        run_cmd(p, "UnSet MYVAR", prompt="1.SYS:>")
        run_cmd(p, "SetEnv GVAR GlobalOK SAVE", prompt="1.SYS:>")
        run_cmd(p, "GetEnv GVAR", ["GlobalOK"], prompt="1.SYS:>")
        run_cmd(p, "If EXISTS ENVARC:GVAR", prompt="1.SYS:>")
        run_cmd(p, "Echo ENV_SAVED", ["ENV_SAVED"], prompt="1.SYS:>")
        run_cmd(p, "EndIf", prompt="1.SYS:>")
        run_cmd(p, "UnSetEnv GVAR SAVE", prompt="1.SYS:>")

        # 2. Full Eval
        print("\n=== [2] Eval ===")
        run_cmd(p, "Eval 0x10 + 5", ["21"], prompt="1.SYS:>")
        run_cmd(p, "Eval 2 + 3 * 4", ["14"], prompt="1.SYS:>")
        run_cmd(p, "Eval (2 + 3) * 4", ["20"], prompt="1.SYS:>")
        run_cmd(p, "Eval 17 MOD 5", ["2"], prompt="1.SYS:>")
        run_cmd(p, "Eval 5 XOR 3", ["6"], prompt="1.SYS:>")
        run_cmd(p, "Eval 1 LSHIFT 4", ["16"], prompt="1.SYS:>")
        run_cmd(p, "Eval 16 RSHIFT 2", ["4"], prompt="1.SYS:>")
        run_cmd(p, 'Eval 255 LFORMAT="HEX=%X4"', ["HEX=00FF"], prompt="1.SYS:>")

        # 3. Universal Redirection, Pipes, Type, Sort, Join, Search
        print("\n=== [3] Redirection, Pipes, Type, Sort, Join, Search ===")
        run_cmd(p, "Echo >RAM:a.txt alpha", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:a.txt beta", prompt="1.SYS:>")
        run_cmd(p, "Echo >NIL: should_not_appear", expect_not=["should_not_appear"], prompt="1.SYS:>")
        run_cmd(p, "Type RAM:a.txt NUMBER", ["1: alpha", "2: beta"], prompt="1.SYS:>")
        run_cmd(p, "Type RAM:a.txt HEX", ["00000000:", "616C7068"], prompt="1.SYS:>")
        run_cmd(p, "Echo >RAM:nums.txt 10", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:nums.txt 2", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:nums.txt 30", prompt="1.SYS:>")
        run_cmd(p, "Sort RAM:nums.txt RAM:nsort.txt NUMERIC", prompt="1.SYS:>")
        run_cmd(p, "Type RAM:nsort.txt NUMBER", ["1: 2", "2: 10", "3: 30"], prompt="1.SYS:>")
        run_cmd(p, "Join RAM:a.txt RAM:nsort.txt AS RAM:joined.txt", prompt="1.SYS:>")
        run_cmd(p, "Search RAM:joined.txt beta", ["beta"], prompt="1.SYS:>")
        run_cmd(p, "Search RAM:joined.txt NO_SUCH_TOKEN QUIET", prompt="1.SYS:>")
        run_cmd(p, "Echo RC=$RC", ["RC=5"], prompt="1.SYS:>")
        run_cmd(p, "List RAM: | Search STDIN joined.txt", ["joined.txt"], prompt="1.SYS:>")

        # 4. Wildcards, MakeDir, Copy ALL CLONE, List LFORMAT, Dir ALL, Rename, MakeLink, Protect, FileNote, SetDate, Delete
        print("\n=== [4] File/Dir Commands, Wildcards, Metadata ===")
        run_cmd(p, "MakeDir RAM:dtest RAM:dtest/sub", prompt="1.SYS:>")
        run_cmd(p, "Echo >RAM:dtest/one.txt hello", prompt="1.SYS:>")
        run_cmd(p, "Echo >RAM:dtest/sub/two.doc world", prompt="1.SYS:>")
        run_cmd(p, "FileNote RAM:dtest/one.txt MyNote", prompt="1.SYS:>")
        run_cmd(p, "SetDate RAM:dtest/one.txt 20-Dec-26 12:34:56", prompt="1.SYS:>")
        run_cmd(p, "Protect RAM:dtest/one.txt -d", prompt="1.SYS:>")
        run_cmd(p, "Delete RAM:dtest/one.txt", ["protected from deletion"], prompt="1.SYS:>")
        run_cmd(p, "List RAM:dtest/one.txt", [": MyNote", "20-Dec-26"], prompt="1.SYS:>")
        run_cmd(p, 'List RAM:dtest ALL LFORMAT="%N|%A|%C"', ["one.txt|", "MyNote", "two.doc|"], prompt="1.SYS:>")
        run_cmd(p, "Dir RAM:dtest ALL", ["one.txt", "two.doc"], prompt="1.SYS:>")
        run_cmd(p, "Copy RAM:dtest RAM:dcopy ALL CLONE QUIET", prompt="1.SYS:>")
        run_cmd(p, "List RAM:dcopy/#?.txt", ["one.txt", ": MyNote"], prompt="1.SYS:>")
        run_cmd(p, "Rename RAM:dcopy/one.txt RAM:dcopy/renamed.txt", prompt="1.SYS:>")
        run_cmd(p, "MakeLink RAM:dcopy/link.txt RAM:dcopy/renamed.txt SOFT", prompt="1.SYS:>")
        run_cmd(p, "Type RAM:dcopy/link.txt", ["hello"], prompt="1.SYS:>")
        run_cmd(p, "Delete RAM:dtest RAM:dcopy ALL FORCE QUIET", prompt="1.SYS:>")

        # 5. CD, Assign, Alias [], Resident, Path, Which, Fault, Why, Date, Version, CPU, Avail, Info, Status
        print("\n=== [5] Shell Built-ins & System Queries ===")
        run_cmd(p, "CD Tests", prompt="1.SYS:Tests>")
        run_cmd(p, "CD /", prompt="1.SYS:>")
        run_cmd(p, "CD SYS:Tests", prompt="1.SYS:Tests>")
        run_cmd(p, "CD :", prompt="1.SYS:>")
        run_cmd(p, "Assign SYS: EXISTS", ["SYS:"], prompt="1.SYS:>")
        run_cmd(p, "Assign NOSUCHDEV: EXISTS", prompt="1.SYS:>")
        run_cmd(p, "Echo AR=$RC", ["AR=5"], prompt="1.SYS:>")
        run_cmd(p, "Alias greet Echo Hello []!", prompt="1.SYS:>")
        run_cmd(p, "greet Amiga", ["Hello Amiga!"], prompt="1.SYS:>")
        run_cmd(p, "UnAlias greet", prompt="1.SYS:>")
        run_cmd(p, "Resident Dir", prompt="1.SYS:>")
        run_cmd(p, "Resident", ["Dir"], prompt="1.SYS:>")
        run_cmd(p, "Which Dir", ["Dir"], prompt="1.SYS:>")
        run_cmd(p, "Which NoSuchCmd999", prompt="1.SYS:>")
        run_cmd(p, "Echo WR=$RC", ["WR=5"], prompt="1.SYS:>")
        run_cmd(p, "Fault 205", ["object not found"], prompt="1.SYS:>")
        run_cmd(p, "Why", ["returncode"], prompt="1.SYS:>")
        run_cmd(p, "Date", ["-"], prompt="1.SYS:>")
        run_cmd(p, "Version dos.library 47", ["dos.library 47.3"], prompt="1.SYS:>")
        run_cmd(p, "Echo VR=$RC", ["VR=0"], prompt="1.SYS:>")
        run_cmd(p, "CPU CHECK 68060", prompt="1.SYS:>")
        run_cmd(p, "Echo CR=$RC", ["CR=0"], prompt="1.SYS:>")
        run_cmd(p, "Avail TOTAL", prompt="1.SYS:>")
        run_cmd(p, "Info", ["AmigaSys"], prompt="1.SYS:>")
        run_cmd(p, "Status", ["Shell", "RexxMast"], prompt="1.SYS:>")

        # 6. Full Execute Script (.KEY/.BRA/.KET/.DEF, LAB/SKIP BACK, nested IF/ELSE/ENDIF), +s auto-exec, Ask, FailAt
        print("\n=== [6] Scripting Engine (Execute, LAB/SKIP BACK, Nested IF, +s, Ask, FailAt) ===")
        run_cmd(p, "Echo >RAM:t.scr .KEY who", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr .DEF who World", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr Set cnt 0", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr LAB top", prompt="1.SYS:>")
        run_cmd(p, 'Echo >>RAM:t.scr "Set cnt *`Eval $$cnt + 1*`"', prompt="1.SYS:>")
        run_cmd(p, 'Echo >>RAM:t.scr "If 3 GT $$cnt VAL"', prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr Skip BACK top", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr EndIf", prompt="1.SYS:>")
        run_cmd(p, 'Echo >>RAM:t.scr "If NOT <who> EQ Nobody"', prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr If 1 EQ 1", prompt="1.SYS:>")
        run_cmd(p, 'Echo >>RAM:t.scr "Echo LOOP_DONE_<who>_$$cnt"', prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr Else", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr Echo BAD_INNER", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr EndIf", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr Else", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr Echo BAD_OUTER", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr EndIf", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:t.scr Quit 0", prompt="1.SYS:>")
        run_cmd(p, "Execute RAM:t.scr Amiga", ["LOOP_DONE_Amiga_3"], expect_not=["BAD_INNER", "BAD_OUTER"], prompt="1.SYS:>")

        # +s script auto-execution without Execute
        run_cmd(p, "Echo >RAM:autoscr Echo AUTO_S_OK", prompt="1.SYS:>")
        run_cmd(p, "Protect RAM:autoscr +s", prompt="1.SYS:>")
        run_cmd(p, "RAM:autoscr", ["AUTO_S_OK"], prompt="1.SYS:>")

        # Ask <file + If WARN
        run_cmd(p, "Echo >RAM:yes.in y", prompt="1.SYS:>")
        run_cmd(p, "Ask <RAM:yes.in Continue?", prompt="1.SYS:>")
        run_cmd(p, "Echo ASK_RC=$RC", ["ASK_RC=5"], prompt="1.SYS:>")

        # FailAt abort inside script
        run_cmd(p, "Echo >RAM:fa.scr FailAt 5", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:fa.scr Search RAM:a.txt MISSING_ZZ QUIET", prompt="1.SYS:>")
        run_cmd(p, "Echo >>RAM:fa.scr Echo SHOULD_ABORT", prompt="1.SYS:>")
        run_cmd(p, "Execute RAM:fa.scr", expect_not=["SHOULD_ABORT"], prompt="1.SYS:>")
        run_cmd(p, "Echo FA_DONE=OK", ["FA_DONE=OK"], prompt="1.SYS:>")

        send_line(p, "Shutdown")
        try:
            p.wait(timeout=20)
        except subprocess.TimeoutExpired:
            p.kill()
        print("\n=====================================================================")
        print("  ALL PHASE 5 AMIGADOS COMMANDS & SCRIPTING CHECKS PASSED!")
        print("=====================================================================")
    finally:
        if p.poll() is None:
            p.kill()
            try:
                p.wait(timeout=5)
            except Exception:
                pass
        if os.path.exists(VARS_PATH):
            try:
                os.remove(VARS_PATH)
            except OSError:
                pass

if __name__ == "__main__":
    main()
