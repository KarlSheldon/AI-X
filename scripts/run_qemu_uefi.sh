#!/usr/bin/env python3
"""
End-to-end automated QEMU + OVMF UEFI test harness for AmigaOS68k:
  1. Boots AmigaOS68k-AmigaDOS-USB.img (GPT FAT32 ESP + PFS3 AmigaSys)
  2. Verifies arrival at 1.SYS:> AmigaDOS 3.1 Shell
  3. Exercises Kickstart LVOs (Amiga Hunk), m68k POSIX ELF (TRAP #0), ARexx IPC,
     AMPL Plugins, .kmod drivers, AmigaDOS C: commands, and HDInstall -> nvme0n1
  4. Captures live GOP framebuffer screenshot to PNG in Artifact Directory
  5. Detaches USB image and reboots directly from installed NVMe HDD to 1.SYS:>!
"""
import os, select, socket, subprocess, sys, time
from PIL import Image

BUILD_DIR = "/home/antigravity/AmigaDev/build/linux-full"
USB_IMG   = os.path.join(BUILD_DIR, "AmigaOS68k-AmigaDOS-USB.img")
NVME_IMG  = os.path.join(BUILD_DIR, "test_target_nvme.img")
MON_SOCK  = "/tmp/qemu_amiga_mon.sock"
ART_DIR   = "/home/antigravity/.gemini/jetski/brain/v1/default/jetski_remote_agents_3p_devbox/d8bd53ff-e5ed-4be8-92d2-afbf225f6b5d"
SHOT_PPM  = "/tmp/amigados_shell.ppm"
SHOT_PNG  = os.path.join(ART_DIR, "amigados_shell_boot.png")

def mon_cmd(cmd):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(MON_SOCK)
    s.recv(4096)
    s.sendall((cmd + "\n").encode())
    time.sleep(0.3)
    out = b""
    s.settimeout(0.5)
    try:
        while True:
            chunk = s.recv(4096)
            if not chunk: break
            out += chunk
    except Exception:
        pass
    s.close()
    return out.decode(errors="replace")

def read_until(proc, needle, timeout_s=45, acc=None):
    if acc is None: acc = ""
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

def launch_qemu(usb_path, nvme_path, vars_path, with_mon=True):
    subprocess.check_call(["cp", "/usr/share/OVMF/OVMF_VARS_4M.fd", vars_path])
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35", "-m", "512M", "-smp", "2",
        "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
        "-drive", f"if=pflash,format=raw,file={vars_path}",
        "-device", "qemu-xhci,id=xhci",
        "-device", "usb-kbd,bus=xhci.0",
        "-device", "usb-mouse,bus=xhci.0",
    ]
    if usb_path:
        cmd += ["-drive", f"id=usb0,if=none,format=raw,file={usb_path}",
                "-device", "usb-storage,bus=xhci.0,drive=usb0"]
    if nvme_path:
        cmd += ["-drive", f"id=nvme0,if=none,format=raw,file={nvme_path}",
                "-device", "nvme,serial=AMIGAOSNVME,drive=nvme0"]
    cmd += [
        "-audiodev", "none,id=snd0", "-device", "ich9-intel-hda", "-device", "hda-duplex,audiodev=snd0",
        "-serial", "stdio", "-display", "none", "-no-reboot",
    ]
    if with_mon:
        if os.path.exists(MON_SOCK): os.remove(MON_SOCK)
        cmd += ["-monitor", f"unix:{MON_SOCK},server,nowait"]
    return subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)

def main():
    # Create blank 160 MiB NVMe SSD target disk
    with open(NVME_IMG, "wb") as f:
        f.truncate(160 * 1024 * 1024)

    print("\n================ PHASE A: USB BOOT -> AMIGADOS 3.1 SHELL ================")
    p = launch_qemu(USB_IMG, NVME_IMG, os.path.join(BUILD_DIR, "OVMF_VARS_USB.fd"))
    try:
        log, ok = read_until(p, "1.SYS:>", 60)
        if not ok:
            print("\nERROR: Did not reach 1.SYS:> prompt!")
            sys.exit(1)

        cmds = [
            ("Version",              "Kickstart version 40.68"),
            ("Libs",                 "intuition.library"),
            ("Devs",                 "console.device"),
            ("Avail",                "total"),
            ("Assign",               "LIBS"),
            ("Dir SYS:",             "Plugins"),
            ("List SYS:Tests",       "hunk_lvo_test"),
            ("Eval 21 * 2",          "42"),
            ("Copy S:Startup-Sequence RAM:ss_copy", "1.SYS:>"),
            ("Search RAM:ss_copy MC68060", "MC68060"),
            ("Rename RAM:ss_copy RAM:ss_ren", "1.SYS:>"),
            ("Delete RAM:ss_ren",    "1.SYS:>"),
            ("KModCtl",              "sample_drv.kmod"),
            ("PluginCtl LIST",       "HelloCmd"),
            ("HelloPlug",            "Dynamic AMPL DOS plugin active"),
            ("IFFInfo",              "EA IFF-85"),
            ("RxSquare",             "12*12=144"),
            ("RX SYS:REXX/test_ipc.rexx", "[AREXX] PASS!"),
            ("SYS:Tests/hunk_lvo_test", "[HUNK-LVO] PASS"),
            ("SYS:Tests/posix_test.elf", "[POSIX-ELF] PASS"),
            ("LoadWB",               "Stage 2 GUI"),
            ("HDPart LIST",          "nvme0n1"),
        ]
        all_ok = True
        for c, expect in cmds:
            send_line(p, c)
            out, hit = read_until(p, expect, 20)
            if not hit:
                print(f"\n!!! COMMAND FAILED: '{c}' (expected '{expect}') !!!")
                all_ok = False
                break
            if expect != "1.SYS:>":
                read_until(p, "1.SYS:>", 10)

        # Capture live GOP framebuffer screenshot right at the populated AmigaDOS 3.1 shell!
        time.sleep(0.5)
        mon_cmd(f"screendump {SHOT_PPM}")
        time.sleep(0.5)
        if os.path.exists(SHOT_PPM):
            im = Image.open(SHOT_PPM)
            im.save(SHOT_PNG)
            print(f"\n[SCREENSHOT] Saved live GOP framebuffer -> {SHOT_PNG} ({im.size})")

        if not all_ok:
            sys.exit(1)

        print("\n================ PHASE B: HDInstall USB -> NVMe SSD ================")
        send_line(p, "HDInstall TARGET nvme0n1 AUTO")
        out, hit = read_until(p, "[HDInstall] SUCCESS!", 180)
        if not hit:
            print("\nERROR: HDInstall failed!")
            sys.exit(1)
        read_until(p, "1.SYS:>", 10)
        send_line(p, "Shutdown")
        p.wait(timeout=15)
    finally:
        if p.poll() is None: p.kill()

    print("\n================ PHASE C: INDEPENDENT NVMe HDD REBOOT (NO USB!) ================")
    p2 = launch_qemu(None, NVME_IMG, os.path.join(BUILD_DIR, "OVMF_VARS_HDD.fd"), with_mon=False)
    try:
        log2, ok2 = read_until(p2, "1.SYS:>", 60)
        if not ok2:
            print("\nERROR: Independent NVMe HDD boot did not reach 1.SYS:>!")
            sys.exit(1)
        send_line(p2, "Info")
        _, hit2 = read_until(p2, "AmigaSys (PFS3)", 15)
        if not hit2 or "on nvme0n1" not in log2:
            print("\nERROR: NVMe root not mounted on HDD reboot!")
            sys.exit(1)
        read_until(p2, "1.SYS:>", 10)
        send_line(p2, "Shutdown")
        p2.wait(timeout=15)
    finally:
        if p2.poll() is None: p2.kill()

    print("\n=====================================================================")
    print("  ALL END-TO-END ACCEPTANCE CHECKS PASSED! (USB + TOOLS + NVMe BOOT)")
    print("=====================================================================")

if __name__ == "__main__":
    main()
