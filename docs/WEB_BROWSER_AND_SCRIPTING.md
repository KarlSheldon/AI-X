# AmigaWeb 1.1 Browser, AmigaWork Suite & Web DataTypes

> **Scope note:** `AmigaWeb` is a **native MC68060 Chromium-style tabbed Workbench web browser** built specifically for AmigaOS68k and powered by **real upstream C libraries cross-compiled from source** into `build/m68k-sysroot` (`/usr/lib`, `/usr/bin`). It is **not** a port of upstream Google Chrome / Chromium (upstream Chromium has no MC68060 / 32-bit big-endian target, requires ≥100 GB disk, Clang/`libc++`/Rust, Linux X11/GTK/seccomp, and >400 MiB RSS).

---

## 1. Architecture

All heavy third-party libraries live on the PFS3 system disk (`/usr/lib/*.a`, `/usr/bin/*`) rather than in Kickstart ROM, keeping `.extrom` and `.text` comfortably within ROM budgets.

| Layer | Component | Location |
|---|---|---|
| Browser UI & Tabs | `AmigaWeb 1.1` (8-tab strip, Back/Forward/Reload/Home, HTTPS `TLS` badge, URL omnibox, Bookmarks, Downloads shelf, DevTools `Console`/`Network`/`Memory` drawer + `[Trim]`) | `/usr/bin/amigaweb` (launched by `SYS:Tools/AmigaWeb`, desktop icon, Tools menu, or `AmigaWeb` CLI) |
| Workbench Bridge | `SYS_AMIGA_LVO` ops `7..15` (`amiga_wb_win_open/blit/poll_event/set_title/close`, `amiga_wb_open_file/drawer`, `amiga_downloads_get_dir/set_dir`, `amiga_dt_decode_argb`); external surface `ew->buf` allocated in the 16 MiB shared ExecPool rather than the 11 MiB kernel heap | `ndk/include_ext/amigaos68k/amiga_lvo.h`, `ndk/libamiga/amiga_elf_bridge.c`, `m68k_kernel/posix/posix_loaders.c` |
| TCP/IP Stack | `MAX_SOCKS=64`, 32 KiB RX / 16 KiB TX windows, out-of-order reassembly, 600 ms retransmit/`TIME_WAIT` timers, non-blocking `EINPROGRESS`, strict `POLLOUT`, connected UDP, `/etc/hosts`, CNAME DNS + 16-entry TTL cache, `/etc/resolv.conf` | `m68k_kernel/net/tcpip_stack.c` |
| Kickstart DataTypes v47.3 | `58` total registered DataTypes (fixed `ObtainDataTypeA()` matching for Web IDs `40..52` + added IDs `53..57`: `markdown`, `office` DOCX/XLSX/PPTX/RTF, `sqlite`, `csv`, `yaml`) | `kickstart/include/datatypes/datatypes.h`, `kickstart/libs/datatypes_lib.c`, `kickstart/libs/datatypes_web.c`, `SYS:Devs/DataTypes/`, `SYS:Classes/DataTypes/` |
| AmigaWork Suite | 8 MC68060 POSIX apps + `AmiRuntime` URL parser integrated from Google Drive `AmigaWork/` and documented clean-room companions (see Section 5) | `apps/amigawork/`, `/usr/bin/*`, `SYS:Tools/*` |
| Downloads Folder | Dedicated desktop `Downloads` drawer (default `SYS:Downloads`) + `SYS:Prefs/Downloads` (`DownloadsPrefs`, IFF `FORM PREF / DNLD`) with relocate & move-existing | `workbench/prefs/wb_prefs.c`, `workbench/desktop/workbench_desktop.c` |

---

## 2. AmigaWeb 1.1 Memory Optimization

`AmigaWeb 1.1` replaces the original oversized static arrays with compact arenas, bounded caches, and explicit trimming so multiple tabs and heavy formats fit comfortably in MC68060 RAM:

| Metric | Before (1.0) | After (1.1, MC68060) | Notes |
|---|---:|---:|---|
| `sizeof(aw_app_t)` | `8,353,032 B` | **`43,470 B`** (`192.2×` smaller) | Eliminated embedded megabyte tab/image buffers |
| `sizeof(aw_tab_t)` | `1,039,704 B` | **`912 B`** | Dynamic node/box/string slab arenas (`AW_MAX_TABS=8`) |
| `raw_html` retention | Kept per tab | **`0 B`** | Parsed into compact DOM slab; raw response buffer freed immediately |
| Inactive-tab layout | Kept for all tabs | Shed on tab switch | `aw_tab_shed_layout()` frees layout boxes; re-laid out on activation |
| Image cache | Per-tab / unbounded | Shared bounded LRU: `4 MiB` (`1 MiB` `--low-mem`), `32` slots | Tracks hits & evictions; cleared by DevTools `[Trim]` |
| Image decode pipeline | Dual RGBA + ARGB | Single-buffer in-place RGBA→ARGB + libjpeg DCT downscale | Cuts peak decode RSS substantially |
| Mono font | Eager load | Lazy load | Loaded only when monospace / DevTools rendering requires it |
| `libcurl` handle | Reallocated per fetch | Reused `g_aw_curl` + `curl_easy_reset()` | FTP sets `CURLOPT_FORBID_REUSE`; HTTP/HTTPS GET retries up to 3× with `CURLOPT_FRESH_CONNECT` and HTTP/1.1 fallback |
| QuickJS runtime | Unbounded | `4 MiB` limit (`2 MiB` `--low-mem`), `256 KiB` max stack | Shared bounded runtime + DOM compatibility stubs (`children`, `insertAdjacentHTML`, `prepend`, `append`, `remove`, `querySelector`, `querySelectorAll`) |
| External WB surface `ew->buf` | 11 MiB kernel heap | 16 MiB shared ExecPool (`exec_alloc_vec` / `MEMF_PUBLIC`) | Prevents Workbench ARGB surface allocations from exhausting kernel heap |
| Linker footprint | Default link + `-lbrotlienc` | `-ffunction-sections -fdata-sections -Wl,--gc-sections`, dropped `-lbrotlienc` | `build/linux-full/amigaweb`: `4,436 KiB` stripped (`text=4,248,151`, `data=291,390`, `bss=13,084`) |

Measured live `[AMIGAWEB-MEM]` readings in QEMU (from `test_amigawork_web_qemu.sh`):
- `SYS:Samples/Web/sample.md`: `struct=43470 arena=8216 nodes=29 boxes=10 img_cache=0 heap_used=73912 mmap=0 free_pool=245576` (`status=200 http=LOCAL`)
- `--low-mem about:memory`: `heap_used=80728 mmap=0 free_pool=341160`
- `ftp://` directory listing: `nodes=59 boxes=23 heap_used=348472 status=221 http=FTP`

DevTools includes a **`Memory`** tab displaying `aw_app_t` size, arena/node/box counts, image cache usage/hits/evictions, heap stats, and a green **`[Trim]`** button that flushes the image cache, sheds inactive-tab layout boxes, and calls `malloc_trim(0)`.

---

## 3. Extended Protocols & Built-In Viewers

Handled in `browser/amigaweb/aw_url.c`, `aw_net.c`, `aw_doc_formats.c`, and `aw_main.c`:

- **Schemes:** `https://` (strict TLS via mbedTLS 3.6.2 + `/etc/ssl/certs/ca-certificates.crt`), `http://`, `ftp://` (PASV + `CURLOPT_FORBID_REUSE`, rendered as clickable HTML directory cards), `file://`, `SYS:`, `RAM:` (`/ram`), `DH0:` (`/sys`), `GDRIVE:` / `gdrive://` (`/mnt/gdrive`), `github://owner/repo` (validated via safe repo rules → `https://api.github.com/repos/...`), `irc://` / `ircs://` (spawns `/usr/bin/amigawebirc` unless `--no-spawn`), `telnet://` (spawns `/usr/bin/amitelnet` unless `--no-spawn`).
- **Internal pages:** `about:memory` (live memory & cache breakdown), `about:apps` (launcher listing for integrated AmigaWork apps & sample files).
- **Built-in HTML viewers:** Markdown (`.md`), JSON (`.json`), CSV/TSV (`.csv`/`.tsv`), PDF (`.pdf` metadata & text preview), FTP listings, local directory listings (styled with card/table layout derived from `AmigaDrive`), SVG/SVGZ, and raster images (`PNG`, `JPEG`, `WebP`, `GIF`).

---

## 4. Upstream C Libraries Ported into `build/m68k-sysroot`

Built reproducibly via `bash posix_gnu/recipes/build_web_sysroot.sh` (static `.a` libs, CLI binaries dynamically linked against `glibc 2.39` so `getaddrinfo()` loads `libnss_files.so.2` / `libnss_dns.so.2` cleanly; `libcurl` includes pre-TCP `Curl_ssl_prewarm_ca()` caching into `g_mbed_ca_cache`):

| Library | Version | Role | Installed Artifacts |
|---|---|---|---|
| **mbedTLS** | `3.6.2` | TLS 1.2 + TLS 1.3, ALPN, SNI, PSA Crypto | `libmbedtls.a`, `libmbedx509.a`, `libmbedcrypto.a`, `/etc/ssl/certs/ca-certificates.crt` |
| **Brotli** | `1.1.0` | RFC 7932 HTTP & WOFF2 decompression (`amigaweb` links dec+common only) | `libbrotlicommon.a`, `libbrotlidec.a`, `libbrotlienc.a`, `/usr/bin/brotli` |
| **nghttp2** | `1.64.0` | HTTP/2 framing & HPACK | `libnghttp2.a` |
| **libcurl** | `8.11.1` | HTTP/1.1, HTTP/2, HTTPS, FTP, Brotli/gzip, redirects, WebSockets (`ws://`/`wss://`) | `libcurl.a`, `/usr/bin/curl` |
| **Lexbor** | `2.4.0` | HTML5 & CSS3 parser | `liblexbor_static.a` |
| **libpng** | `1.6.44` | PNG decoder | `libpng16.a` |
| **libjpeg-turbo** | `3.0.4` | JPEG decoder (portable C, DCT downscale) | `libjpeg.a` |
| **libwebp** | `1.4.0` | WebP decoder | `libwebp.a`, `libsharpyuv.a` |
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
| `amigawebirc` | **Drive port** (`AmigaWork/AmigaWebIRC`, MIT) | `577 KiB` | Ported from bsdsocket/AmiSSL/GadTools to POSIX sockets + mbedTLS 3.6.2 + Workbench surface GUI; fixed 1-byte `memmove` overflow and overlapping `snprintf` UB in `join_channel()`; resets hold timer after first ready blit |
| `amitelnet` | **Drive port** (`AmigaWork/AmiTelnet`, MIT) | `9 KiB` | `telnet.c`/`telnet.h` retained verbatim; `main.c` ported to POSIX sockets & `telnet://` URI CLI |
| `amigaftp60` | **Drive port** (`AmigaWork/AmigaFTP60`, MIT) | `81 KiB` | C++17 (dynamic `libstdc++.so.6`); `SYS:`/`RAM:` (`/ram`)/`GDRIVE:` path mapping, `SIGPIPE` ignore, `SO_REUSEADDR` |
| `amijs` | **Drive port** (MuJS 1.3.12, ISC) | `161 KiB` | Lightweight alternate JS CLI interpreter (`COPYING` preserved in `apps/amigawork/amijs/`) |
| `amiwork` | **Drive port** (`AmigaWork/AmiWork`, MIT) | `1,483 KiB` | `github.c` & `archive_safe_name()` retained; `RAM:`→`/ram`, zlib ZIP extractor (rejects `../` path traversal), libcurl/mbedTLS fetcher |
| `amiruntime` | **Drive port** (`AmigaWork/AmiRuntime/url.c`, MIT) | *(library)* | Sources retained in `apps/amigawork/amiruntime/`; extended in `browser/amigaweb/aw_url.c` for Amiga volumes & extra schemes |
| `amigamarkdown` | **Clean-room companion** *(not stored on Drive; matches `AmiWorkPCKimi/README.md` & `GITHUB-SYNC-MANIFEST.md`)* | `9 KiB` | `--to-html` Markdown converter matching `AmigaWork` suite scope |
| `amigajson` | **Clean-room companion** *(documented in `AmiWorkPCKimi/README.md` & `GITHUB-SYNC-MANIFEST.md`)* | `17 KiB` | `--validate` and pretty-print JSON CLI |
| `amigapdf` | **Clean-room companion** *(documented in `AmiWorkPCKimi/README.md` & `GITHUB-SYNC-MANIFEST.md`)* | `9 KiB` | `--info` PDF metadata/page inspector |

---

## 6. Kickstart `datatypes.library` v47.3 (`58` Types)

- Fixed `ObtainDataTypeA()` descriptor matching for the 13 Web DataTypes (`40..52`: `HTML`, `CSS`, `JavaScript`, `JSON`, `XML`/RSS/Atom, `SVG`/`SVGZ`, `WOFF`, `WOFF2`, `Ogg`, `WebM`, `Brotli`, `WASM`, `MHTML`).
- Added 5 new clean-room DataTypes (`53..57`):
  - `53`: **`markdown`** (`.md`, `.markdown`)
  - `54`: **`office`** (DOCX, XLSX, PPTX, RTF)
  - `55`: **`sqlite`** (SQLite 3 database header & schema summary)
  - `56`: **`csv`** (`.csv` tabular text)
  - `57`: **`yaml`** (`.yaml`, `.yml`)
- Populated real sample files in `SYS:Samples/Web/`, including a valid minimal PDF 1.4 file (`sample.pdf`), `sample.md`, `sample.json`, `sample.csv`, `sample.rtf`, `sample.docx`, `sample.sqlite`, and `sample.yaml`.

---

## 7. CLI Usage

```text
AmigaWeb [--url <url>] [--insecure] [--low-mem] [--mem-stats] [--no-spawn]
         [--open-devtools] [--devtools-network] [--devtools-memory]
         [--download <url>] [--dump-dom] [--ready-marker <str>]
         [--hold-ms <ms>] [--version]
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
- See `SYS:NDK/Docs/WebBrowser.guide` and `SYS:NDK/Examples/AmigaOS68k/10_wb_surface_demo.c` for a minimal POSIX-hybrid example using `amiga_wb_win_open/blit/poll_event/close` and `amiga_downloads_get_dir`.
