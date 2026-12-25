#!/usr/bin/env python3
"""
Live QEMU Q35 + OVMF verification for Wave 1 AmigaOS 3.1/3.2 completeness:
  - 68060.library, reqtools.library, openurl.library, resource.library, gadgets/fuelgauge.gadget
  - FileSystem.resource
  - Flush, Resident, Mount summary
  - NDK Example 13 (SYS:Tools/ReActionDemo --selftest --hold 3) -> reaction_wb_app.png
  - WBRun SYS:Tools/ReActionDemo -> [REACTION-WB-APP] WBSTARTUP PASS
"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu_cmd_runner import QemuSession

DEFAULT_PNG_DIR = (
    "/home/antigravity/.gemini/jetski/brain/"
    "v1/default/jetski_remote_agents_3p_devbox/d8bd53ff-e5ed-4be8-92d2-afbf225f6b5d"
)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--png-dir", default=DEFAULT_PNG_DIR)
    args = ap.parse_args()

    q = QemuSession(mem="1024M", tag="w1apps", smp=2, echo=True)
    try:
        _, ok = q.boot(timeout_s=150)
        if not ok:
            print("FAIL: Workbench 3.2 did not reach 1.SYS:> prompt")
            sys.exit(1)

        checks = [
            ("LIBS", ["68060.library", "reqtools.library", "openurl.library", "resource.library", "gadgets/fuelgauge.gadget"], 25),
            ("DEVS", ["FileSystem.resource"], 25),
            ("Flush", ["Flushed unused libraries"], 25),
            ("Resident", ["Name"], 25),
            ("Mount", ["Mounted"], 25),
        ]
        for line, expects, tmo in checks:
            ok, why, _ = q.run(line, expects, tmo)
            if not ok:
                print(f"FAIL: {why}")
                sys.exit(1)

        q.send("SYS:Tools/ReActionDemo --selftest --hold 3")
        _, hit_rx = q.read_until("[9] ReAction WM_OPEN OK", 40)
        if not hit_rx:
            print("FAIL: ReActionDemo did not report [9] ReAction WM_OPEN OK")
            sys.exit(1)
        time.sleep(0.8)
        q.screenshot(args.png_dir, "reaction_wb_app")
        _, hit_pass = q.read_until("[REACTION-WB-APP] PASS", 40)
        if not hit_pass:
            print("FAIL: ReActionDemo did not print [REACTION-WB-APP] PASS")
            sys.exit(1)
        _, hit_p = q.read_until("1.SYS:>", 40)
        if not hit_p:
            print("FAIL: timeout waiting for prompt after ReActionDemo")
            sys.exit(1)

        ok, why, _ = q.run("WBRun SYS:Tools/ReActionDemo", ["[REACTION-WB-APP] WBSTARTUP PASS"], 45)
        if not ok:
            print(f"FAIL: {why}")
            sys.exit(1)

        faults = q.mmu_faults()
        print(f"\n[SUMMARY] Wave 1 QEMU test finished. MMU faults={faults}")
        if faults != 0:
            print("FAIL: unexpected MMU faults detected")
            sys.exit(1)
        print("[PASS] ALL WAVE 1 AMIGAOS COMPLETENESS CHECKS PASSED!")
    finally:
        q.close()


if __name__ == "__main__":
    main()
