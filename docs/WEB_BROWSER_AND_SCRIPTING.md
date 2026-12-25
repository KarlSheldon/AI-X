# AmigaWeb 1.3 Browser, AmigaWork Suite & Web DataTypes

> **Scope note:** `AmigaWeb` is a **native MC68060 Chromium-style tabbed Workbench web browser** built specifically for AmigaOS68k and powered by **real upstream C libraries cross-compiled from source** into `build/m68k-sysroot` (`/usr/lib`, `/usr/bin`). It is **not** a port of upstream Google Chrome / Chromium (upstream Chromium has no MC68060 / 32-bit big-endian target, requires ≥100 GB disk, Clang/`libc++`/Rust, Linux X11/GTK/seccomp, and >400 MiB RSS).

---

## 1. Architecture

All heavy third-party libraries live on the PFS3 system disk (`/usr/lib/*.a`, `/usr/bin/*`) rather than in Kickstart ROM, keeping `.extrom` (`724.8 KiB` / `960 KiB` cap) and `.text` (`362.4 KiB` / `485 KiB` cap) comfortably within ROM budgets.

| Layer | Component | Location |
|---|---|---|
| Browser UI & Tabs | `AmigaWeb 1.3` (8-tab strip, Back/Forward/Reload/Home, HTTPS `TLS` badge, URL omnibox, Bookmarks incl. `SQLite`/`Plugins`, Downloads shelf, DevTools `Console`/`Network`/`Memory` drawer + `[Trim]`) | `/usr/bin/amigaweb` (launched by `SYS:Tools/AmigaWeb`, desktop icon, Tools menu, or `AmigaWeb` CLI) |
| Workbench Bridge | `SYS_AMIGA_LVO` ops `7..15` + ops `24` (`amiga_mem_query`) & `25` (`amiga_dt_decode_text`); contiguous copies in ops `8`/`15`; `ext_win_on_redraw()` uses fast `ClipRect`-span `wb_memcpy` **`gfx_blit_argb_opaque()`**; external surface `ew->buf` allocated in the 16 MiB shared ExecPool | `ndk/include_ext/amigaos68k/amiga_lvo.h`, `ndk/libamiga/amiga_elf_bridge.c`, `m68k_kernel/posix/posix_loaders.c`, `kickstart/libs/graphics_layers.c` |
| Fast Strict-TLS CA | Curated 22-root **`/etc/ssl/certs/ca-fast.crt`** (`30 KiB` vs `178 KiB` / 121 roots) generated at image build; full bundle remains intact for automatic one-shot strict-TLS fallback on `CURLE_PEER_FAILED_VERIFICATION` | `image/mkusbimg.py`, `browser/amigaweb/aw_net.c`, `tools/gdrived/gdrived.c`, `apps/amigawork/amiwork/amiwork.c` |
| AMPL Plugins | 4 staged manifests (`IFFMeta`, `HelloCmd`, **`WebAccel` v1.2**, `RexxMath`); `plugins.c` shrunk manifest temp buffer (`4096 → 1024 B`), exact `EXEC=` allocation, and fixed `code_buf` leaks | `plugins/manager/plugins.c`, `SYS:Plugins/web_accel.plugin` |
| TCP/IP Stack | `MAX_SOCKS=64`, 32 KiB RX / 16 KiB TX windows, out-of-order reassembly, 600 ms retransmit/`TIME_WAIT` timers, non-blocking `EINPROGRESS`, strict `POLLOUT`, connected UDP, `/etc/hosts`, CNAME DNS + 16-entry TTL cache, `/etc/resolv.conf` | `m68k_kernel/net/tcpip_stack.c` |
| Kickstart DataTypes v47.3 | `58` total registered DataTypes (Web IDs `40..52` + IDs `53..57`: `markdown`, `office`, `sqlite`, `csv`, `yaml`); 16.16 fixed-point scalers, bounded 2 KiB MIME/SVG probe, bulk `dw_sb_write()`, FLAC/MP2/MP3 peak heap reductions | `kickstart/libs/datatypes_lib.c`, `datatypes_web.c`, `dt_audio_codecs.c`, `SYS:Devs/DataTypes/`, `SYS:Classes/DataTypes/` |
| AmigaWork Suite | 8 MC68060 POSIX apps + `AmiRuntime` URL parser integrated from Google Drive `AmigaWork/` and clean-room companions (see Section 5) | `apps/amigawork/`, `/usr/bin/*`, `SYS:Tools/*` |
| Downloads Folder | Dedicated desktop `Downloads` drawer (default `SYS:Downloads`) + `SYS:Prefs/Downloads` (`DownloadsPrefs`, IFF `FORM PREF / DNLD`) with relocate & move-existing | `workbench/prefs/wb_prefs.c`, `workbench/desktop/workbench_desktop.c` |

---

## 2. AmigaWeb 1.3 Speed & Memory Optimization

`AmigaWeb 1.3` builds on 1.1/1.2's compact arenas with fast strict-TLS CA verification, default HTTP/1.1 (`--http2` opt-in), `ClipRect`-span opaque Kickstart blitting, 2-way `96 KiB` glyph caching without bytecode hinting, SWAR 2-channel text blending, and true cross-process `RAD:` cache read-back:

| Metric / Component | Before (`1.0` / `1.2`) | After (`AmigaWeb 1.3`, MC68060) | Notes |
|---|---:|---:|---|
| `sizeof(aw_app_t)` | `8,353,032 B` (1.0) / `44,384 B` (1.2) | **`44,394 B`** (`188.2×` smaller) | Includes HTTP/`RAD:` LRU metadata, HMEM telemetry, CA/HTTP2 flags (`46,944 B` on x86_64 host) |
| `sizeof(aw_tab_t)` | `1,039,704 B` (1.0) | **`912 B`** | Dynamic node/box/string slab arenas (`AW_MAX_TABS=8`) |
| `raw_html` retention | Kept per tab | **`0 B`** | Parsed into compact DOM slab; raw response buffer freed immediately |
| FreeType glyph cache | 256-slot direct `64 KiB` + hinting (1.2) | **2-way 512-slot, `96 KiB` slab, `FT_LOAD_NO_HINTING`** | Zero per-glyph `malloc`, pre-opened mono face, SWAR 2-channel blend, 4×-unrolled `aw_fill_rect()` |
| Workbench window blit | Per-pixel `Layer_PointVisible` alpha (1.2) | **`gfx_blit_argb_opaque()` `ClipRect`-span `wb_memcpy`** | Optimized `gfx_blit_argb_alpha()` too (`a==255` fast path); **`blit_ms = 190–280ms`** on `900×600` surface |
| Image cache & scaling | Per-tab / float scaling | Shared bounded LRU: `4 MiB` (`1 MiB` `--low-mem`), `32` slots | In-place RGBA→ARGB, libjpeg DCT downscale, 16.16 fixed-point `aw_downscale_argb_inplace()` |
| HTTP/HTTPS & `RAD:` cache | RAM-only / write-only spill (1.2) | Bounded LRU (`24` slots, `2 MiB`/`512 KiB`) + **binary `AWC1` `.awc` `RAD:` read-back** | Cross-process `RAD-CACHE` (`0ms` hit, `req_count=1` across separate processes); `RAD:`/`RAD0:`..`RAD3:` browsable |
| Strict-TLS CA bundle | `121` roots / `178 KiB` (1.2) | **22-root `ca-fast.crt` (`30 KiB`, `5.9×` smaller)** | Auto-upgrades to full `ca-certificates.crt` on `CURLE_PEER_FAILED_VERIFICATION`; also wired into `gdrived` & `amiwork` |
| HTTP protocol default | `CURL_HTTP_VERSION_2TLS` (1.2) | **`CURL_HTTP_VERSION_1_1` (`--http2` opt-in)** | Eliminates Cloudflare/edge HTTP/2 framing retries; keeps `br, gzip, deflate` |
| DOM/CSS matching | Linear `strcasecmp` + $O(L^2)$ `strncat` | FNV-1a `aw_hash_cs`/`aw_hash_ci` + `512 B` stack buffer + $O(L)$ `aw_dom_get_text_rec()` | Cuts layout/selector CPU time and small-block churn |
| JavaScript runtime | QuickJS always allocated | `--js-engine qjs\|mujs\|off` + dynamic script buffer | `mujs`: invokes `/usr/bin/amijs` with **zero QuickJS heap** |
| DataTypes v47.3 codecs | `512 KiB` FLAC / `2.3 MB` MP2-MP3 `pcm` | FLAC `max_bs` (**`32 KiB`, `16×` smaller**), pre-scanned exact MP2/MP3 `pcm` (**`~45×` smaller**) | 16.16 fixed-point scalers, `2 KiB` MIME/SVG probe, bulk `dw_sb_write()` |
| `amigaweb` / `gdrived` / `amigawebirc` | `4,436 KiB` / `1,534,816 B` / `bss=56,668 B` | **`4,452 KiB`** (`-lwebpdecoder`) / **`1,531,961 B`** (`-Os`, `--gc-sections`, no `-lbrotlienc`) / **`bss=42,204 B` (`-14.5 KiB`)** | `amiwork` curl tuning + `malloc_trim(0)`; `bpc` `106 KiB`, `bp` `25 KiB` (`--gc-sections`) |

Measured live QEMU **Before (`1.2`) vs. After (`1.3`)** speed & heap readings (0 MMU faults):

| Benchmark (QEMU TCG) | `AmigaWeb 1.2` | `AmigaWeb 1.3` | Speedup / Savings |
|---|---:|---:|---|
| `SYS:Samples/Web/sample.md` `render_ms` | `5,980 ms` | **`2,760 ms`** (`blit_ms=240ms`, glyph `77.9%` hit) | **`2.17×` faster** |
| `--low-mem about:memory` `render_ms` | `6,480 ms` | **`3,190 ms`** (`blit_ms=570ms`, glyph `83.8%` hit) | **`2.03×` faster** |
| `--js-engine mujs` mock HTTP `render_ms` / `heap_used` | `4,210 ms` / `411,336 B` | **`1,990 ms` / `228,960 B`** (`blit_ms=300ms`) | **`2.12×` faster**, **`-44.3%` heap** |
| `ftp://` listing `render_ms` / `heap_used` | `4,460 ms` / `415,496 B` | **`1,750 ms` / `232,744 B`** (`blit_ms=190ms`) | **`2.55×` faster**, **`-44.0%` heap** |
| `https://example.com` wall time (strict TLS) | `88.0 s` | **`64.6 s`** *(incl. 1 transient `rc=52` retry)* | **`-23.4 s` (`-26.6%`)** |
| `GET https://example.com` primary / `/s.js` | `43,070 ms` / `2,920 ms` | **`30,830 ms` / `1,270 ms`** (`ca-fast.crt`, 0 fallback) | **`1.40×` / `2.30×` faster** |
| HighMem `RAD:` cross-process reload (`-m 8G`) | *(cold re-fetch)* | **`http=RAD-CACHE` (`0 ms`, `rad_hits=1`, `req_count=1`)** | **Zero network I/O** |

*(Note: `[AMIGAWEB-MEM]` prints immediately before the first frame draw, so `glyph_cache` reads `0` there while `[AMIGAWEB-PERF]` and the DevTools `Memory` tab show live slab bytes/hits/misses and real elapsed `Frame:`/`Blit:` milliseconds.)*

DevTools includes a **`Memory`** tab displaying `aw_app_t` size, live `Frame:` & `Blit:` ms, arena/node/box counts, image/HTTP/`RAD:`/glyph (`96 KiB` 2-way) cache stats, Exec/HighMem/RAD telemetry, active JS engine & TLS CA profile (`fast`/`full`), and a green **`[Trim]`** button that flushes all caches, sheds inactive-tab layout boxes, and calls `malloc_trim(0)`.

---

## 3. Extended Protocols, Internal Pages & Built-In Viewers

Handled in `browser/amigaweb/aw_url.c`, `aw_net.c`, `aw_doc_formats.c`, and `aw_main.c`:

- **Schemes:** `https://` (strict TLS via mbedTLS 3.6.2 + `ca-fast.crt` with automatic fallback to `ca-certificates.crt`), `http://`, `ftp://` (PASV + `CURLOPT_FORBID_REUSE`, clickable HTML directory cards), `file://`, `SYS:`, `RAM:` (`/ram`), `RAD:`/`RAD0:`..`RAD3:` (`/mnt/rad0`..`/mnt/rad3`, recognized in both `aw_url.c` and `aw_main.c` so `RAD:.aw_cache` browses locally), `DH0:` (`/sys`), `GDRIVE:` / `gdrive://` (`/mnt/gdrive`), `github://owner/repo` (validated → `https://api.github.com/repos/...`), `irc://` / `ircs://` (spawns `/usr/bin/amigawebirc` unless `--no-spawn`), `telnet://` (spawns `/usr/bin/amitelnet` unless `--no-spawn`).
- **Internal pages:** `about:memory` (live memory, HTTP/`RAD:`/image/glyph caches, TLS CA bundle, HighMem/RAD inspector), `about:plugins` (AMPL OS plugins from `SYS:Plugins/` incl. `WebAccel` v1.2, Kickstart DataTypes v47.3 summary, HighMem/RAD/CA/GDrive mounts), `about:apps` (integrated AmigaWork apps & sample files).
- **Built-in HTML viewers:** Markdown (`.md`), JSON (`.json`), CSV/TSV (`.csv`/`.tsv`), PDF (`.pdf` metadata & text preview), FTP listings, local directory listings, SVG/SVGZ, raster images (`PNG`, `JPEG`, `WebP`, `GIF`), plus **native Kickstart DataTypes v47.3 text decoding via `SYS_AMIGA_LVO` op 25 (`amiga_dt_decode_text`)** for `.docx`, `.xlsx`, `.pptx`, `.rtf`, `.sqlite`, `.yaml`, `.woff`, `.woff2`, `.mht`, and archives (`ZIP`, `LHA`, `7z`, `TAR`, `GZ`, `BZ2`, `XZ`, `RAR`).

---

## 4. Upstream C Libraries Ported into `build/m68k-sysroot`

Built reproducibly via `bash posix_gnu/recipes/build_web_sysroot.sh` (static `.a` libs, CLI binaries dynamically linked against `glibc 2.39` so `getaddrinfo()` loads `libnss_files.so.2` / `libnss_dns.so.2` cleanly; `libcurl` includes pre-TCP `Curl_ssl_prewarm_ca()` caching into `g_mbed_ca_cache`):

| Library | Version | Role | Installed Artifacts |
|---|---|---|---|
| **mbedTLS** | `3.6.2` | TLS 1.2 + TLS 1.3, ALPN, SNI, PSA Crypto | `libmbedtls.a`, `libmbedx509.a`, `libmbedcrypto.a`, `/etc/ssl/certs/ca-certificates.crt`, `/etc/ssl/certs/ca-fast.crt` (image build) |
| **Brotli** | `1.1.0` | RFC 7932 HTTP & WOFF2 decompression (`amigaweb` & `gdrived` link dec+common only) | `libbrotlicommon.a`, `libbrotlidec.a`, `libbrotlienc.a`, `/usr/bin/brotli` |
| **nghttp2** | `1.64.0` | HTTP/2 framing & HPACK | `libnghttp2.a` |
| **libcurl** | `8.11.1` | HTTP/1.1, HTTP/2, HTTPS, FTP, Brotli/gzip, redirects, WebSockets (`ws://`/`wss://`) | `libcurl.a`, `/usr/bin/curl` |
| **Lexbor** | `2.4.0` | HTML5 & CSS3 parser | `liblexbor_static.a` |
| **libpng** | `1.6.44` | PNG decoder | `libpng16.a` |
| **libjpeg-turbo** | `3.0.4` | JPEG decoder (portable C, DCT downscale) | `libjpeg.a` |
| **libwebp** | `1.4.0` | WebP decoder (`amigaweb` links `-lwebpdecoder` only) | `libwebp.a`, `libwebpdecoder.a`, `libsharpyuv.a` |
| **FreeType** | `2.13.3` | TTF, OTF, WOFF, WOFF2 text rasterization (zlib + png + brotli) | `libfreetype.a` |
| **QuickJS-NG** | `0.8.0` | ES2023/ES2024 JavaScript engine (`DOM`, `fetch`, `WebSocket`, `WebAssembly`) | `libqjs.a`, `/usr/bin/qjs` |
| **Wasm3** | `0.5.0` | WebAssembly `.wasm` interpreter (big-endian MC68060) | `libm3.a`, `/usr/bin/wasm3` |
| **Lua** | `5.4.7` | `<script type="text/lua">` + CLI scripting | `liblua.a`, `/usr/bin/lua`, `/usr/bin/luac` |
| **NanoSVG** | `master` | Vector `<svg>` rasterizer headers | `/usr/include/nanosvg/{nanosvg,nanosvgrast}.h` |

---

## 5. Incorporated `AmigaWork` MC68060 Applications

Staged to `/usr/bin/`, `SYS:Tools/` icons, Workbench launchers, and AmigaDOS CLI commands. Licensing notices are retained in `apps/amigawork/THIRD-PARTY-NOTICES.txt`.

| Binary | Source Provenance | Size (stripped) | Notes & Adaptations |
|---|---|---:|---|
| `amigawebirc` | **Drive port** (`AmigaWork/AmigaWebIRC`, MIT) | `577 KiB` | Ported to POSIX sockets + mbedTLS 3.6.2 + WB surface GUI; trimmed static BSS (`-14.5 KiB`) and pre-clipped row-pointer `draw_str()` |
| `amitelnet` | **Drive port** (`AmigaWork/AmiTelnet`, MIT) | `9 KiB` | `telnet.c`/`telnet.h` retained verbatim; `main.c` ported to POSIX sockets & `telnet://` URI CLI |
| `amigaftp60` | **Drive port** (`AmigaWork/AmigaFTP60`, MIT) | `81 KiB` | C++17 (dynamic `libstdc++.so.6`); `SYS:`/`RAM:` (`/ram`)/`GDRIVE:` path mapping, `SIGPIPE` ignore, `SO_REUSEADDR` |
| `amijs` | **Drive port** (MuJS 1.3.12, ISC) | `161 KiB` | Lightweight JS CLI & `--js-engine mujs` backend (`COPYING` preserved in `apps/amigawork/amijs/`) |
| `amiwork` | **Drive port** (`AmigaWork/AmiWork`, MIT) | `1,483 KiB` | `github.c` & `archive_safe_name()` retained; `ca-fast.crt` + auto fallback, curl tuning, `malloc_trim(0)` after `extract_zip()` |
| `amiruntime` | **Drive port** (`AmigaWork/AmiRuntime/url.c`, MIT) | *(library)* | Sources retained in `apps/amigawork/amiruntime/`; extended in `browser/amigaweb/aw_url.c` for Amiga volumes & extra schemes |
| `amigamarkdown` | **Clean-room companion** | `9 KiB` | `--to-html` Markdown converter matching `AmigaWork` suite scope |
| `amigajson` | **Clean-room companion** | `17 KiB` | `--validate` and pretty-print JSON CLI |
| `amigapdf` | **Clean-room companion** | `9 KiB` | `--info` PDF metadata/page inspector |

---

## 6. Kickstart `datatypes.library` v47.3 (`58` Types)

- Web DataTypes (`40..52`): `HTML`, `CSS`, `JavaScript`, `JSON`, `XML`/RSS/Atom, `SVG`/`SVGZ`, `WOFF`, `WOFF2`, `Ogg`, `WebM`, `Brotli`, `WASM`, `MHTML`.
- Document/Data DataTypes (`53..57`): `markdown`, `office` (DOCX/XLSX/PPTX/RTF), `sqlite`, `csv`, `yaml`.
- 1.2/1.3 optimizations: 16.16 fixed-point x-stepping in `dt_scale_argb_fit()` and `dt_ycbcr_to_argb_fit()`, bounded `2 KiB` MIME/SVG scan in `dt_open_memory()`, bulk `dw_sb_write()` in `datatypes_web.c`, FLAC `sub_buf` sized to STREAMINFO `max_blocksize` (`32 KiB` vs `512 KiB`), and MP2/MP3 `pcm` pre-scanned & exact-sized (vs fixed `2,304,000 B`).

---

## 7. CLI Usage

```text
AmigaWeb [--url <url>] [--insecure] [--full-ca] [--http2] [--low-mem] [--no-cache]
         [--js-engine qjs|mujs|off] [--mem-stats] [--perf-stats] [--no-spawn]
         [--open-devtools] [--devtools-network] [--devtools-memory]
         [--download <url>] [--dump-dom] [--ready-marker <str>]
         [--hold-ms <ms>] [--version]
AmigaWeb --url about:plugins
AmigaWeb --url about:memory --low-mem --mem-stats --perf-stats
AmigaWeb --js-engine mujs --url http://example.com/
AmigaWeb --url RAD:.aw_cache
AmigaWeb --url SYS:Samples/Web/sample.sqlite
AmigaWebIRC [--no-tls] [irc://host[:port]/#channel]
AmiTelnet [-p <port>] <host> | telnet://host[:port]
AmigaFTP60 <cmds...>
AmiJS -e "print(21*2)"
AmiWork <subcommand>
AmigaMarkdown --to-html <file.md>
AmigaJSON --validate <file.json>
AmigaPDF --info <file.pdf>
DTInfo SYS:Samples/Web/sample.sqlite
DownloadsPrefs [SHOW | SET <dir> [MOVE] | RESET]
Downloads
curl https://example.com/
brotli -d < file.br
qjs -e "console.log(6*7)"
wasm3 SYS:Samples/Web/sample.wasm --func add 20 22
lua -e "print(2^10)"
```

---

## 8. Downloads Relocation & NDK Integration

- Default folder: `SYS:Downloads` (POSIX `/sys/Downloads`).
- `DownloadsPrefs` persists `wb_downloads_prefs_t` to `ENV:Sys/downloads.prefs` and `ENVARC:Sys/downloads.prefs` using IFF `FORM PREF / DNLD`.
- Moving via `DownloadsPrefs SET RAM:MyDownloads MOVE` creates the target directory, moves existing user files (preserving `README.txt`), updates the desktop `Downloads` icon target, and updates `amiga_downloads_get_dir()` immediately for `AmigaWeb` and NDK apps.
- See `SYS:NDK/Docs/WebBrowser.guide` and `SYS:NDK/Examples/AmigaOS68k/10_wb_surface_demo.c` for a minimal POSIX-hybrid example using `amiga_wb_win_open/blit/poll_event/close`, `amiga_mem_query`, `amiga_dt_decode_text`, and `amiga_downloads_get_dir`.
