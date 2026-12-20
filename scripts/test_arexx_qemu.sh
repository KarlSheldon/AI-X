#!/usr/bin/env python3
"""
End-to-end live QEMU regression test for Phase 6:
  - rexxsyslib.library v36.23 m68k LVOs + live PutMsg(FindPort("REXX")) IPC
  - REXX:test_ipc.rexx backward compatibility
  - Full ARexx 1.15 language (nested comments, continuations, hex/bin strings,
    precedence, float, **, %, //, stems + DROP, DO/LEAVE/ITERATE/SELECT/IF-ELSE-DO,
    recursive PROCEDURE EXPOSE, PARSE, INTERPRET, SIGNAL, PUSH/QUEUE/PULL/QUEUED)
  - 40+ BIFs, file I/O BIFs, rexxsupport.library, rexxmathlib.library
  - Rexxc CLI tools (RXSET, RXLIB, WaitForPort, TS/TE)
  - Live OPTIONS RESULTS IPC across all 8 host ports
"""
import os, select, shutil, subprocess, sys, time

BUILD_DIR = "/home/antigravity/AmigaDev/build/linux-full"
USB_IMG   = os.path.join(BUILD_DIR, "AmigaOS68k-AmigaDOS-USB.img")
VARS_PATH = os.path.join(BUILD_DIR, "OVMF_VARS_AREXX.fd")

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
        time.sleep(0.006)

def run_cmd(proc, cmd, expect_all=None, expect_not=None, timeout_s=30, prompt="1.SYS:>"):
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

def write_rexx_script(proc, path, lines):
    for i, ln in enumerate(lines):
        op = ">" if i == 0 else ">>"
        # Escape AmigaDOS Echo metacharacters (*, ", $, `) in order
        esc = ln.replace('*', '**').replace('"', '*"').replace('$', '$$').replace('`', '*`')
        run_cmd(proc, f'Echo {op} {path} "{esc}"')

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
        "-drive", f"if=none,id=usbdisk,format=raw,file={USB_IMG}",
        "-device", "usb-storage,bus=xhci.0,drive=usbdisk",
        "-display", "none", "-serial", "stdio", "-no-reboot",
    ]
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        print("\n=== Booting USB image in QEMU for Phase 6 ARexx tests ===")
        _, ok = read_until(proc, "1.SYS:>", 60)
        if not ok:
            print("FAIL: did not reach AmigaDOS prompt")
            sys.exit(1)

        # 1. Live m68k Hunk rexxsyslib.library LVO & PutMsg(REXX) test
        print("\n--- [1/5] rexxsyslib.library LVO & REXX MsgPort test ---")
        run_cmd(proc, "SYS:Tests/rexx_lvo_test", expect_all=["[REXX-LVO] PASS"], expect_not=["FAIL"])

        # 2. Existing REXX:test_ipc.rexx
        print("\n--- [2/5] REXX:test_ipc.rexx ---")
        run_cmd(proc, "RX REXX:test_ipc.rexx", expect_all=[
            "ARexx Ports:", "REXX", "COMMAND", "WORKBENCH", "PRINTER",
            "MULTIVIEW.1", "AMIGAGUIDE.1", "TEXTEDIT.1", "CALCULATOR.1",
            "rexxsupport.library", "rexxmathlib.library",
            "10+32=42 HEX=2A", "AMIGAOS68K",
            "[AREXX-IPC] Sent via Exec MsgPort to COMMAND!", "[AREXX] PASS!",
        ])

        # 3. ARexx 1.15 core language + recursion + stems + PARSE + INTERPRET + SIGNAL + queue
        print("\n--- [3/5] ARexx 1.15 language suite ---")
        write_rexx_script(proc, "RAM:lang.rexx", [
            "/* outer /* nested comment */ still comment */",
            "msg = 'HI' || ,",
            "  'THERE'",
            "SAY 'CONT=' || msg 'HEX=' || '4142'x 'BIN=' || '01000011'b",
            "SAY 'PREC=' || (2+3*4) 'POW=' || (2**10) 'IDIV=' || (17%5) 'REM=' || (17//5) 'FLT=' || (7/2)",
            "a. = 'DEF'",
            "idx = 'K1'",
            "a.idx = 99",
            "SAY 'STEM=' || a.k1 || '/' || a.miss",
            "DROP a.",
            "SAY 'DROPPED=' || a.k1",
            "s = 0",
            "DO i = 1 TO 10",
            "  IF i = 3 THEN ITERATE i",
            "  IF i = 6 THEN LEAVE i",
            "  s = s + i",
            "END",
            "SAY 'LOOP=' || s",
            "v = 2",
            "SELECT",
            "  WHEN v = 1 THEN SAY 'SEL=BAD'",
            "  WHEN v = 2 THEN DO",
            "    SAY 'SEL=TWO'",
            "  END",
            "  OTHERWISE SAY 'SEL=OTHER'",
            "END",
            "IF 1 = 0 THEN SAY 'IF=BAD'",
            "ELSE DO",
            "  SAY 'IF=ELSEOK'",
            "END",
            "SAY 'FACT=' || fact(5)",
            "CALL bump",
            "SAY 'EXP=' || RESULT || '/' || gcnt",
            "PARSE VALUE 'alpha beta gamma' WITH p1 p2 p3",
            "SAY 'PARSE=' || p1 || '-' || p2 || '-' || p3",
            "INTERPRET 'iv = 123 + 4'",
            "SAY 'INTERP=' || iv",
            "PUSH 'first'",
            "QUEUE 'second'",
            "PUSH 'top'",
            "q1 = ''; q2 = ''; q3 = ''",
            "PULL q1; PULL q2; PULL q3",
            "SAY 'Q=' || q1 || ',' || q2 || ',' || q3 || ',' || QUEUED()",
            "SIGNAL tgt",
            "SAY 'SIG=BAD'",
            "tgt:",
            "SAY 'SIG=OK'",
            "SAY 'SRCLN=' || (SOURCELINE() > 10)",
            "SAY '[LANG] PASS'",
            "EXIT 0",
            "fact: PROCEDURE",
            "  PARSE ARG n",
            "  IF n <= 1 THEN RETURN 1",
            "  RETURN n * fact(n - 1)",
            "bump: PROCEDURE EXPOSE gcnt",
            "  gcnt = 77",
            "  RETURN 88",
        ])
        run_cmd(proc, "RX RAM:lang.rexx", expect_all=[
            "CONT=HITHERE HEX=AB BIN=C",
            "PREC=14 POW=1024 IDIV=3 REM=2 FLT=3.5",
            "STEM=99/DEF",
            "DROPPED=A.K1",
            "LOOP=12",
            "SEL=TWO",
            "IF=ELSEOK",
            "FACT=120",
            "EXP=88/77",
            "PARSE=alpha-beta-gamma",
            "INTERP=127",
            "Q=TOP,FIRST,SECOND,0",
            "SIG=OK",
            "SRCLN=1",
            "[LANG] PASS",
        ], expect_not=["SEL=BAD", "IF=BAD", "SIG=BAD"])

        # 4. BIFs, File I/O, rexxsupport, rexxmathlib & Rexxc CLI tools
        print("\n--- [4/5] 40+ BIFs, File I/O, rexxsupport, rexxmathlib & Rexxc ---")
        run_cmd(proc, "RXSET MYCLIP clipval")
        run_cmd(proc, "RXSET", expect_all=["MYCLIP=clipval"])
        run_cmd(proc, "RXLIB ADD dummy.library")
        run_cmd(proc, "RXLIB", expect_all=["rexxsupport.library", "rexxmathlib.library", "dummy.library"])
        run_cmd(proc, "RXLIB REM dummy.library")
        run_cmd(proc, "WaitForPort CALCULATOR.1")

        write_rexx_script(proc, "RAM:bifs.rexx", [
            "SAY 'STR1=' || LEFT('Hello',3) RIGHT('Hello',2) CENTER('X',5,'-') SUBSTR('ABCDEF',2,3)",
            "SAY 'STR2=' || LOWER('AbC') REVERSE('abc') STRIP('  hi  ') COPIES('ab',2)",
            "SAY 'STR3=' || POS('cd','abcdef') LASTPOS('a','ababa') INDEX('abcdef','de') ABBREV('hello','he',2)",
            "SAY 'STR4=' || WORDS('one two three') WORD('one two three',2) DELWORD('a b c d',2,2) SUBWORD('a b c d',2,2)",
            "SAY 'STR5=' || SPACE('a   b   c',1,'_') COMPRESS('a b c') TRANSLATE('abc','123','abc') INSERT('X','abcd',2)",
            "SAY 'STR6=' || OVERLAY('ZZ','abcdef',3) DELSTR('abcdef',2,3) VERIFY('123a','0123456789') COMPARE('abc','axc')",
            "SAY 'CNV=' || D2X(255,4) X2D('FF') C2X('A') X2C('42') B2D('1010') D2B(10) B2X('01001010')",
            "SAY 'DT=' || DATATYPE('123','N') DATATYPE('abc','N') DATATYPE('101','B') DATATYPE('FF','X')",
            "SAY 'MTH=' || ABS(-5) SIGN(-9) MAX(3,9,2) MIN(3,9,2) TRUNC(3.14159,2) DIGITS()",
            "SAY 'RML=' || SQRT(16) POW(2,8) FLOOR(3.9) CEIL(3.1) TRUNC(SIN(0),2) TRUNC(COS(0),2)",
            "SAY 'CLIP=' || GETCLIP('MYCLIP') SETCLIP('TMPCLIP','ok99') GETCLIP('TMPCLIP')",
            "SAY 'IO=' || OPEN('f','RAM:rxio.txt','W') WRITELN('f','line1') WRITELN('f','line2') CLOSE('f')",
            "SAY 'RD=' || EXISTS('RAM:rxio.txt') OPEN('f','RAM:rxio.txt','R') LINES('f') READLN('f') READLN('f') EOF('f') CLOSE('f')",
            "SAY 'SUP=' || MAKEDIR('RAM:rxdir') WORD(STATEF('RAM:rxdir'),1) DELETE('RAM:rxdir')",
            "SAY 'PRT=' || OPENPORT('MYRXPORT') SHOW('P','MYRXPORT') CLOSEPORT('MYRXPORT')",
            "SAY '[BIFS] PASS'",
        ])
        run_cmd(proc, "RX RAM:bifs.rexx", expect_all=[
            "STR1=Hel lo --X-- BCD",
            "STR2=abc cba hi abab",
            "STR3=3 5 4 1",
            "STR4=3 two a d b c",
            "STR5=a_b_c abc 123 abXcd",
            "STR6=abZZef aef 4 2",
            "CNV=00FF 255 41 B 10 1010 4A",
            "DT=1 0 1 1",
            "MTH=5 -1 9 2 3.14 9",
            "RML=4 256 3 4 0 1",
            "CLIP=clipval 1 ok99",
            "IO=1 6 6 1",
            "RD=1 1 2 line1 line2 1 1",
            "SUP=1 DIR 1",
            "PRT=1 1 1",
            "[BIFS] PASS",
        ])

        # 5. Live OPTIONS RESULTS IPC across ALL 8 host ports
        print("\n--- [5/5] All 8 host ports OPTIONS RESULTS IPC ---")
        write_rexx_script(proc, "RAM:ports.rexx", [
            "OPTIONS RESULTS",
            "ADDRESS REXX 'RETURN 21+21'",
            "SAY 'P_REXX=' || RC || ':' || RESULT",
            "ADDRESS COMMAND 'Echo cmd_res_ok'",
            "SAY 'P_CMD=' || RC || ':' || RESULT",
            "ADDRESS WORKBENCH 'VERSION'",
            "SAY 'P_WB=' || RC || ':' || RESULT",
            "ADDRESS PRINTER 'GET'",
            "SAY 'P_PRN=' || RC || ':' || POS('DRIVER=PDF', RESULT)",
            "ADDRESS MULTIVIEW.1 'OPEN RAM:rxio.txt'",
            "ADDRESS MULTIVIEW.1 'CURRENT'",
            "SAY 'P_MV=' || RC || ':' || RESULT",
            "ADDRESS AMIGAGUIDE.1 'OPEN SYS:Docs/help.guide'",
            "ADDRESS AMIGAGUIDE.1 'LINK INTRO'",
            "ADDRESS AMIGAGUIDE.1 'CURRENT'",
            "SAY 'P_AG=' || RC || ':' || RESULT",
            "ADDRESS TEXTEDIT.1 'NEW'",
            "ADDRESS TEXTEDIT.1 'INSERT hello world'",
            "ADDRESS TEXTEDIT.1 'GETLINE 1'",
            "SAY 'P_TE=' || RC || ':' || RESULT",
            "ADDRESS CALCULATOR.1 'EVAL 3*(4+5)'",
            "SAY 'P_CALC=' || RC || ':' || RESULT",
            "SAY '[PORTS] PASS'",
        ])
        run_cmd(proc, "RX RAM:ports.rexx", expect_all=[
            "P_REXX=0:42",
            "P_CMD=0:cmd_res_ok",
            "P_WB=0:Workbench 47.3",
            "P_PRN=0:1",
            "P_MV=0:RAM:rxio.txt",
            "P_AG=0:SYS:Docs/help.guide:INTRO",
            "P_TE=0:hello world",
            "P_CALC=0:27",
            "[PORTS] PASS",
        ])

        print("\n=== ALL 5 PHASE 6 AREXX TEST GROUPS PASSED ===")
    finally:
        proc.kill()
        proc.wait()
        if os.path.exists(VARS_PATH):
            os.remove(VARS_PATH)

if __name__ == "__main__":
    main()
