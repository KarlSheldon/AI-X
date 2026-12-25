# AmigaWeb 1.2 Browser, AmigaWork Suite & Web DataTypes

> **Scope note:** `AmigaWeb` is a **native MC68060 Chromium-style tabbed Workbench web browser** built specifically for AmigaOS68k and powered by **real upstream C libraries cross-compiled from source** into `build/m68k-sysroot` (`/usr/lib`, `/usr/bin`). It is **not** a port of upstream Google Chrome / Chromium (upstream Chromium has no MC68060 / 32-bit big-endian target, requires ≥100 GB disk, Clang/`libc++`/Rust, Linux X11/GTK/seccomp, and >400 MiB RSS).

---

## 1. Architecture

All heavy third-party libraries live on the PFS3 system disk (`/usr/lib/*.a`, `/usr/bin/*`) rather than in Kickstart ROM, keeping `.extrom` (`723.5 KiB` / `960 KiB` cap) and `.text` (`362.4 KiB` / `485 KiB` cap) comfortably within ROM budgets.

| Layer | Component | Location |
|---|---|---|
| Browser UI & Tabs | `AmigaWeb 1.2` (8-tab strip, Back/Forward/Reload/Home, HTTPS `TLS` badge, URL omnibox, Bookmarks incl. `SQLite`/`Plugins`, Downloads shelf, DevTools `Console`/`Network`/`Memory` drawer + `[Trim]`) | `/usr/bin/amigaweb` (launched by `SYS:Tools/AmigaWeb`, desktop icon, Tools menu, or `AmigaWeb` CLI) |
| Workbench Bridge | `SYS_AMIGA_LVO` ops `7..15` (`amiga_wb_win_open/blit/poll_event/set_title/close`, `amiga_wb_open_file/drawer`, `amiga_downloads_get_dir/set_dir`, `amiga_dt_decode_argb`) + ops `24` (`amiga_mem_query`) & `25` (`amiga_dt_decode_text`); contiguous copies in ops `8`/`15`; external surface `ew->buf` allocated in the 16 MiB shared ExecPool | `ndk/include_ext/amigaos68k/amiga_lvo.h`, `ndk/libamiga/amiga_elf_bridge.c`, `m68k_kernel/posix/posix_loaders.c` |
| AMPL Plugins | 4 staged manifests (`IFFMeta`, `HelloCmd`, **`WebAccel` v1.2**, `RexxMath`); `plugins.c` shrunk manifest temp buffer (`4096 → 1024 B`), exact `EXEC=` allocation, and fixed `code_buf` leaks on duplicate/invalid plugins | `plugins/manager/plugins.c`, `SYS:Plugins/web_accel.plugin` |
| TCP/IP Stack | `MAX_SOCKS=64`, 32 KiB RX / 16 KiB TX windows, out-of-order reassembly, 600 ms retransmit/`TIME_WAIT` timers, non-blocking `EINPROGRESS`, strict `POLLOUT`, connected UDP, `/etc/hosts`, CNAME DNS + 16-entry TTL cache, `/etc/resolv.conf` | `m68k_kernel/net/tcpip_stack.c` |
| Kickstart DataTypes v47.3 | `58` total registered DataTypes (Web IDs `40..52` + IDs `53..57`: `markdown`, `office`, `sqlite`, `csv`, `yaml`); 16.16 fixed-point scalers, bounded 2 KiB MIME/SVG probe, bulk `dw_sb_write()`, FLAC/MP2/MP3 peak heap reductions | `kickstart/libs/datatypes_lib.c`, `datatypes_web.c`, `dt_audio_codecs.c`, `SYS:Devs/DataTypes/`, `SYS:Classes/DataTypes/` |
| AmigaWork Suite | 8 MC68060 POSIX apps + `AmiRuntime` URL parser integrated from Google Drive `AmigaWork/` and clean-room companions (see Section 5) | `apps/amigawork/`, `/usr/bin/*`, `SYS:Tools/*` |
| Downloads Folder | Dedicated desktop `Downloads` drawer (default `SYS:Downloads`) + `SYS:Prefs/Downloads` (`DownloadsPrefs`, IFF `FORM PREF / DNLD`) with relocate & move-existing | `workbench/prefs/wb_prefs.c`, `workbench/desktop/workbench_desktop.c` |

---

## 2. AmigaWeb 1.2 Memory & Speed Optimization

`AmigaWeb 1.2` builds on the 1.1 compact arena architecture with glyph caching, bounded HTTP/HTTPS caching, optional `RAD:` spill, hashed DOM/CSS matching, selectable JS engine (`QuickJS`, `MuJS`, or `off`), native DataTypes v47.3 viewing, and support-tool slimming:

| Metric / Component | Before | After (`AmigaWeb 1.2`, MC68060) | Notes |
|---|---:|---:|---|
| `sizeof(aw_app_t)` | `8,353,032 B` (1.0) | **`44,384 B`** (`188.2×` smaller) | Includes HTTP LRU metadata, `RAD:` cache dir, HighMem telemetry (`43,470 B` in 1.1) |
| `sizeof(aw_tab_t)` | `1,039,704 B` (1.0) | **`912 B`** | Dynamic node/box/string slab arenas (`AW_MAX_TABS=8`) |
| `raw_html` retention | Kept per tab | **`0 B`** | Parsed into compact DOM slab; raw response buffer freed immediately |
| Inactive-tab layout | Kept for all tabs | Shed on tab switch | `aw_tab_shed_layout()` frees layout boxes; re-laid out on activation |
| FreeType glyph cache | Uncached (re-rasterized every draw) | **`256` slots, single `64 KiB` slab** | Zero per-glyph `malloc`, font px-size caching, `aw_div255()`, opaque/pre-clipped blitting (`76.8%` hit rate on `sample.md`: 582 hits / 176 misses / `10,176 B`) |
| Image cache & scaling | Per-tab / float scaling | Shared bounded LRU: `4 MiB` (`1 MiB` `--low-mem`), `32` slots | In-place RGBA→ARGB, libjpeg DCT downscale, 16.16 fixed-point `aw_downscale_argb_inplace()`, probe-before-alloc DT fallback |
| HTTP/HTTPS GET cache | None | Shared bounded LRU: `2 MiB` (`512 KiB` `--low-mem`), `24` slots, `128 KiB`/item, `300s` TTL | Optional write-through spill to `RAD:` (`/mnt/rad0/.aw_cache`) when mounted; bypassed with `--no-cache` |
| DOM/CSS matching | Linear `strcasecmp` + heap decl buffer + $O(L^2)$ `strncat` | FNV-1a `aw_hash_cs`/`aw_hash_ci` + `512 B` stack buffer + cursor $O(L)$ `aw_dom_get_text_rec()` | Cuts layout/selector CPU time and small-block churn |
| JavaScript runtime | QuickJS always allocated (`256 KiB` script buf) | `--js-engine qjs\|mujs\|off` + dynamic script buffer | `qjs`: `4 MiB` (`2 MiB` `--low-mem`), `256 KiB` stack; `mujs`: invokes `/usr/bin/amijs` with **zero QuickJS heap** |
| Startup hardware detection | Fixed budgets | `SYS_AMIGA_LVO` op `24` (`amiga_mem_query`) | Auto-enables low-mem budgets if `exec_free_bytes < 4 MiB`; mounts `/mnt/rad0/.aw_cache` when `rad_count > 0` |
| DataTypes v47.3 scalers & audio | Float scaling, unbounded probe, `512 KiB` FLAC / `2.3 MB` MP2/MP3 `pcm` | 16.16 fixed-point scalers, `2 KiB` MIME/SVG probe, bulk `dw_sb_write()`, FLAC `max_bs` (**`32 KiB`, `16×` smaller**), pre-scanned exact MP2/MP3 `pcm` (**`~45×` smaller** for `melody.mp3`) | Keeps Kickstart kernel heap well below ceiling under heavy media |
| `amigaweb` binary | `-lwebp -lsharpyuv` (`4,436 KiB` stripped, 1.1) | **`-lwebpdecoder`** (`4,452 KiB` stripped, `+16 KiB` net with all 1.2 features) | `-ffunction-sections -fdata-sections -Wl,--gc-sections`, no `-lbrotlienc` |
| `gdrived` binary | `-O2` + `-lbrotlienc` (`1,491 KiB` stripped, `1,534,816 B` dec) | **`-Os` + `--gc-sections` + dropped `-lbrotlienc`** (`1,531,624 B` dec, `-3,192 B`) | Curl tuned: `NOSIGNAL`, `BUFFERSIZE=16384`, `MAXCONNECTS=2`, `DNS_CACHE_TIMEOUT=120` |
| `amigawebirc` binary | `bss=56,668 B` (`645,659 B` dec) | **`bss=42,204 B` (`-14,464 B`!)** (`631,299 B` dec) | Trimmed static scrollback/outbuf + pre-clipped row-pointer `draw_str()` |
| `amiwork` / `bpc` / `bp` | Default link | Curl tuning + `malloc_trim(0)` (`amiwork`); `--gc-sections` (`bpc` `106 KiB`, `bp` `25 KiB`) | Tighter working sets across companion tools |

Measured live `[AMIGAWEB-MEM]` and `[AMIGAWEB-PERF]` readings in QEMU (from `test_amigawork_web_qemu.sh`, 0 MMU faults):
- `SYS:Samples/Web/sample.md`:
  `struct=44384 arena=8216 nodes=29 boxes=10 img_cache=0 http_cache=0 glyph_cache=0 heap_used=140408 mmap=0 free_pool=244616`
  `render_ms=5980 glyph_hits=582 glyph_misses=176 glyph_bytes=10176 http_hits=0 http_misses=0 hmem_free=640 rad=0`
- `--low-mem about:memory`:
  `struct=44384 arena=8216 nodes=82 boxes=34 heap_used=149400 free_pool=272488`
  `render_ms=6480 glyph_hits=509 glyph_misses=118 glyph_bytes=8302 hmem_free=640 rad=0`
- `--js-engine mujs http://10.0.2.2:<port>/sample.html`:
  `struct=44384 nodes=10 boxes=3 http_cache=97 heap_used=411336`
  `render_ms=4350 glyph_hits=20 glyph_misses=57 glyph_bytes=4612 http_hits=0 http_misses=1 hmem_free=640 rad=0`
- `ftp://`:
  `nodes=59 boxes=23 status=221 http=FTP render_ms=5010 glyph_hits=97 glyph_misses=104 glyph_bytes=7668`

*(Note: `[AMIGAWEB-MEM]` prints immediately before the first frame draw, so `glyph_cache` reads `0` there while `[AMIGAWEB-PERF]` and the DevTools `Memory` tab show live slab bytes/hits/misses after rendering.)*

DevTools includes a **`Memory`** tab displaying `aw_app_t` size, frame render time, arena/node/box counts, image/HTTP/glyph cache usage & hit/miss/eviction stats, Exec/HighMem/RAD telemetry, active JS engine profile, and a green **`[Trim]`** button that flushes image, HTTP, and glyph caches, sheds inactive-tab layout boxes, and calls `malloc_trim(0)`.

---

## 3. Extended Protocols, Internal Pages & Built-In Viewers

Handled in `browser/amigaweb/aw_url.c`, `aw_net.c`, `aw_doc_formats.c`, and `aw_main.c`:

- **Schemes:** `https://` (strict TLS via mbedTLS 3.6.2 + `/etc/ssl/certs/ca-certificates.crt`), `http://`, `ftp://` (PASV + `CURLOPT_FORBID_REUSE`, clickable HTML directory cards), `file://`, `SYS:`, `RAM:` (`/ram`), `RAD:`/`RAD0:`..`RAD3:` (`/mnt/rad0`..`/mnt/rad3`), `DH0:` (`/sys`), `GDRIVE:` / `gdrive://` (`/mnt/gdrive`), `github://owner/repo` (validated → `https://api.github.com/repos/...`), `irc://` / `ircs://` (spawns `/usr/bin/amigawebirc` unless `--no-spawn`), `telnet://` (spawns `/usr/bin/amitelnet` unless `--no-spawn`).
- **Internal pages:** `about:memory` (live memory, HTTP/image/glyph caches, HighMem/RAD inspector), `about:plugins` (AMPL OS plugins from `SYS:Plugins/` incl. `WebAccel` v1.2, Kickstart DataTypes v47.3 summary, HighMem/RAD/GDrive mounts), `about:apps` (integrated AmigaWork apps & sample files).
- **Built-in HTML viewers:** Markdown (`.md`), JSON (`.json`), CSV/TSV (`.csv`/`.tsv`), PDF (`.pdf` metadata & text preview), FTP listings, local directory listings, SVG/SVGZ, raster images (`PNG`, `JPEG`, `WebP`, `GIF`), plus **native Kickstart DataTypes v47.3 text decoding via `SYS_AMIGA_LVO` op 25 (`amiga_dt_decode_text`)** for `.docx`, `.xlsx`, `.pptx`, `.rtf`, `.sqlite`, `.yaml`, `.woff`, `.woff2`, `.mht`, and archives (`ZIP`, `LHA`, `7z`, `TAR`, `GZ`, `BZ2`, `XZ`, `RAR`).

---

## 4. Upstream C Libraries Ported into `build/m68k-sysroot`

Built reproducibly via `bash posix_gnu/recipes/build_web_sysroot.sh` (static `.a` libs, CLI binaries dynamically linked against `glibc 2.39` so `getaddrinfo()` loads `libnss_files.so.2` / `libnss_dns.so.2` cleanly; `libcurl` includes pre-TCP `Curl_ssl_prewarm_ca()` caching into `g_mbed_ca_cache`):

| Library | Version | Role | Installed Artifacts |
|---|---|---|---|
| **mbedTLS** | `3.6.2` | TLS 1.2 + TLS 1.3, ALPN, SNI, PSA Crypto | `libmbedtls.a`, `libmbedx509.a`, `libmbedcrypto.a`, `/etc/ssl/certs/ca-certificates.crt` |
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
| `amigawebirc` | **Drive port** (`AmigaWork/AmigaWebIRC`, MIT) | `577 KiB` | Ported to POSIX sockets + mbedTLS 3.6.2 + WB surface GUI; 1.2 trimmed static BSS (`-14.5 KiB`) and added pre-clipped row-pointer `draw_str()` |
| `amitelnet` | **Drive port** (`AmigaWork/AmiTelnet`, MIT) | `9 KiB` | `telnet.c`/`telnet.h` retained verbatim; `main.c` ported to POSIX sockets & `telnet://` URI CLI |
| `amigaftp60` | **Drive port** (`AmigaWork/AmigaFTP60`, MIT) | `81 KiB` | C++17 (dynamic `libstdc++.so.6`); `SYS:`/`RAM:` (`/ram`)/`GDRIVE:` path mapping, `SIGPIPE` ignore, `SO_REUSEADDR` |
| `amijs` | **Drive port** (MuJS 1.3.12, ISC) | `161 KiB` | Lightweight JS CLI & `--js-engine mujs` backend (`COPYING` preserved in `apps/amigawork/amijs/`) |
| `amiwork` | **Drive port** (`AmigaWork/AmiWork`, MIT) | `1,483 KiB` | `github.c` & `archive_safe_name()` retained; curl buffer tuning + `malloc_trim(0)` after `extract_zip()` |
| `amiruntime` | **Drive port** (`AmigaWork/AmiRuntime/url.c`, MIT) | *(library)* | Sources retained in `apps/amigawork/amiruntime/`; extended in `browser/amigaweb/aw_url.c` for Amiga volumes & extra schemes |
| `amigamarkdown` | **Clean-room companion** | `9 KiB` | `--to-html` Markdown converter matching `AmigaWork` suite scope |
| `amigajson` | **Clean-room companion** | `17 KiB` | `--validate` and pretty-print JSON CLI |
| `amigapdf` | **Clean-room companion** | `9 KiB` | `--info` PDF metadata/page inspector |

---

## 6. Kickstart `datatypes.library` v47.3 (`58` Types)

- Web DataTypes (`40..52`): `HTML`, `CSS`, `JavaScript`, `JSON`, `XML`/RSS/Atom, `SVG`/`SVGZ`, `WOFF`, `WOFF2`, `Ogg`, `WebM`, `Brotli`, `WASM`, `MHTML`.
- Document/Data DataTypes (`53..57`): `markdown`, `office` (DOCX/XLSX/PPTX/RTF), `sqlite`, `csv`, `yaml`.
- 1.2 optimizations: 16.16 fixed-point x-stepping in `dt_scale_argb_fit()` and `dt_ycbcr_to_argb_fit()`, bounded `2 KiB` MIME/SVG scan in `dt_open_memory()`, bulk `dw_sb_write()` in `datatypes_web.c`, FLAC `sub_buf` sized to STREAMINFO `max_blocksize` (`32 KiB` vs `512 KiB`), and MP2/MP3 `pcm` pre-scanned & exact-sized (vs fixed `2,304,000 B`).

---

## 7. CLI Usage

```text
AmigaWeb [--url <url>] [--insecure] [--low-mem] [--no-cache]
         [--js-engine qjs|mujs|off] [--mem-stats] [--perf-stats] [--no-spawn]
         [--open-devtools] [--devtools-network] [--devtools-memory]
         [--download <url>] [--dump-dom] [--ready-marker <str>]
         [--hold-ms <ms>] [--version]
AmigaWeb --url about:plugins
AmigaWeb --url about:memory --low-mem --mem-stats --perf-stats
AmigaWeb --js-engine mujs --url http://example.com/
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
