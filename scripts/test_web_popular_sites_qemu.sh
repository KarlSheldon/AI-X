#!/usr/bin/env python3
"""
Wave 4 Live QEMU verification for AmigaWeb default homepage (https://www.google.com/)
and a matrix of popular real-world websites, plus internet speed metrics.
Captures screenshots into --png-dir (default: artifact directory).
"""
import argparse
import os
import re
import select
import socket
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu_cmd_runner import QemuSession

DEFAULT_PNG_DIR = (
    "/home/antigravity/.gemini/jetski/brain/"
    "v1/default/jetski_remote_agents_3p_devbox/d8bd53ff-e5ed-4be8-92d2-afbf225f6b5d"
)

SITES = [
    ("google_default", None, "web4_google_default"),
    ("wikipedia_amiga", "https://en.wikipedia.org/wiki/Amiga", "web4_wikipedia"),
    ("hackernews", "https://news.ycombinator.com/", "web4_hackernews"),
    ("aminet", "https://aminet.net/", "web4_aminet"),
    ("cnn_lite", "https://lite.cnn.com/", "web4_cnn_lite"),
    ("github_explore", "https://github.com/explore", "web4_github"),
    ("duckduckgo_html", "https://html.duckduckgo.com/html/", "web4_ddg"),
    ("example", "https://example.com/", "web4_example"),
]


def wait_for_ready(q, timeout_s=75):
    acc = ""
    start = time.time()
    while time.time() - start < timeout_s:
        if "[AMIGAWEB-READY]" in acc:
            return acc, True, time.time() - start
        r, _, _ = select.select([q.p.stdout], [], [], 0.25)
        if r:
            ch = os.read(q.p.stdout.fileno(), 4096)
            if not ch:
                break
            txt = ch.decode(errors="replace")
            acc += txt
            q.log.append(txt)
            if q.echo:
                sys.stdout.write(txt)
                sys.stdout.flush()
    return acc, False, time.time() - start


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--png-dir", default=DEFAULT_PNG_DIR)
    ap.add_argument("--echo", action="store_true", default=True)
    args = ap.parse_args()

    q = QemuSession(mem="2048M", tag="web4", smp=4, echo=args.echo)
    results = []
    try:
        _, ok = q.boot(timeout_s=180)
        if not ok:
            print("FAIL: boot failed")
            return 1

        for name, url, png_name in SITES:
            print(f"\n================ SITE: {name} ================")
            if url is None:
                cmd = "AmigaWeb --perf-stats --mem-stats --hold-ms 2500"
            else:
                cmd = f"AmigaWeb --perf-stats --mem-stats --hold-ms 2500 --url \"{url}\""
            q.send(cmd)
            out, got_ready, wall = wait_for_ready(q, timeout_s=80)
            if got_ready:
                time.sleep(0.5)
                q.screenshot(args.png_dir, png_name)
            tail, _ = q.read_until("1.SYS:>", 20)
            combined = out + tail
            m_ready = re.search(r"\[AMIGAWEB-READY\]\s*([^\r\n]+)", combined)
            m_perf = re.search(r"\[AMIGAWEB-PERF\]\s*([^\r\n]+)", combined)
            ready_line = m_ready.group(1) if m_ready else "NO_READY"
            perf_line = m_perf.group(1) if m_perf else ""
            results.append((name, got_ready, wall, ready_line, perf_line))
            print(f"[SITE-RESULT] {name}: ok={got_ready} wall={wall:.1f}s {ready_line}")
            if perf_line:
                print(f"[SITE-PERF]   {perf_line}")

        print(f"\n================ WAVE 4 POPULAR SITES SUMMARY (MMU={q.mmu_faults()}) ================")
        for name, ok_s, wall, ready_line, perf_line in results:
            print(f"  {name:18s} {'OK' if ok_s else 'FAIL':4s} {wall:5.1f}s  {ready_line}")
        with open("/tmp/web4_serial.log", "w") as lf:
            lf.write("".join(q.log))
    finally:
        q.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
