#!/usr/bin/env python3
r"""
Live QEMU Q35 + OVMF verification for Milestone 1:
  - All 4 loadable ELF64 .kmod expansion drivers loaded via UEFI \boot\kmods\
  - [KMOD-GFX] RTG accelerated framebuffer ops online
  - [KMOD-AC97] standby beside Intel HDA
  - [PRN-KMOD] 64 KiB printer spooler online
  - KModCtl LIST shows all 4 modules
  - InitPrinter, PrintFiles SYS:Samples/readme.txt, GraphicDump create real spool files
"""
import os, select, subprocess, sys, time

BUILD_DIR = "/home/antigravity/AmigaDev/build/linux-full"
USB_IMG   = os.path.join(BUILD_DIR, "AmigaOS68k-AmigaDOS-USB.img")

def read_until(proc, needle, timeout_s=90, acc=""):
    start = time.time()
    while time.time() - start < timeout_s:
        if needle in acc:
            return acc, True
        r, _, _ = select.select([proc.stdout], [], [], 0.2)
        if r:
            ch = os.read(proc.stdout.fileno(), 4096)
            if not ch: break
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
    vars_path = os.path.join(BUILD_DIR, "OVMF_VARS_KMOD_PRN.fd")
    subprocess.check_call(["cp", "/usr/share/OVMF/OVMF_VARS_4M.fd", vars_path])
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35", "-m", "1024M", "-smp", "2",
        "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={vars_path}",
        "-device", "qemu-xhci,id=xhci",
        "-drive", f"id=usb0,if=none,format=raw,snapshot=on,file={USB_IMG}",
        "-device", "usb-storage,bus=xhci.0,drive=usb0",
        "-audiodev", "none,id=snd0", "-device", "ich9-intel-hda", "-device", "hda-duplex,audiodev=snd0",
        "-serial", "stdio", "-display", "none", "-no-reboot",
    ]
    p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    try:
        log, ok = read_until(p, "Amiga Workbench 3.2 (v47.10) active!", 120)
        if not ok:
            print("FAIL: Workbench 3.2 did not boot")
            sys.exit(1)
        for tok in ("sample_drv.kmod", "gfx_rtg.kmod", "audio_ac97.kmod", "printer_spool.kmod",
                    "[KMOD-GFX]", "[KMOD-AC97]", "[PRN-KMOD]", "KMods=4"):
            if tok not in log:
                print(f"FAIL: missing boot token '{tok}'")
                sys.exit(1)
        _, ok = read_until(p, "1.SYS:>", 45, acc=log)
        if not ok:
            print("FAIL: no 1.SYS:> prompt")
            sys.exit(1)

        cmds = [
            ("KModCtl LIST", "printer_spool.kmod"),
            ("InitPrinter", "ONLINE"),
            ("PrintFiles SYS:Samples/readme.txt", "job_0001.escp"),
            ("GraphicDump", "graphic_dump.ppm"),
            ("Dir /tmp/PrintSpool", "graphic_dump.ppm"),
        ]
        for c, expect in cmds:
            send_line(p, c)
            out, hit = read_until(p, expect, 45)
            if not hit:
                print(f"FAIL: '{c}' missing '{expect}'")
                sys.exit(1)
            if "1.SYS:>" not in out:
                read_until(p, "1.SYS:>", 25)

        send_line(p, "Shutdown")
        p.wait(timeout=20)
        print("\n=====================================================================")
        print("  MILESTONE 1 PASSED! (4 .kmod drivers + printer.device spooler)")
        print("=====================================================================")
    finally:
        if p.poll() is None:
            p.kill()

if __name__ == "__main__":
    main()
