# AmigaWeb Browser, Upstream Web Stack & Scripting Engines

> **Scope note:** `AmigaWeb` is a **native MC68060 Chromium-style tabbed Workbench web browser** built specifically for AmigaOS68k and powered by **real upstream C libraries cross-compiled from source** into `build/m68k-sysroot` (`/usr/lib`, `/usr/bin`). It is **not** a port of upstream Google Chrome / Chromium (upstream Chromium has no MC68060 / 32-bit big-endian target, requires ≥100 GB disk, Clang/`libc++`/Rust, Linux X11/GTK/seccomp, and >400 MiB RSS).

---

## 1. Architecture

All heavy third-party libraries live on the PFS3 system disk (`/usr/lib/*.a`, `/usr/bin/*`) rather than in Kickstart ROM, keeping `.extrom` and `.text` well under the `485 KiB` ROM budget.

| Layer | Component | Location |
|---|---|---|
| Browser UI & Tabs | `AmigaWeb` (8-tab strip, Back/Forward/Reload/Home, HTTPS lock, URL omnibox, Bookmarks, Downloads shelf, DevTools Console+Network drawer) | `/usr/bin/amigaweb` (launched by `SYS:Tools/AmigaWeb`, desktop icon, Tools menu, or `AmigaWeb` CLI) |
| Workbench Bridge | `SYS_AMIGA_LVO` ops `7..15` (`amiga_wb_win_open/blit/poll_event/set_title/close`, `amiga_wb_open_file/drawer`, `amiga_downloads_get_dir/set_dir`, `amiga_dt_decode_argb`) | `ndk/include_ext/amigaos68k/amiga_lvo.h`, `ndk/libamiga/amiga_elf_bridge.c`, `m68k_kernel/posix/posix_loaders.c` |
| TCP/IP Stack | `MAX_SOCKS=64`, 32 KiB RX / 16 KiB TX windows, out-of-order reassembly, 400 ms retransmit/`TIME_WAIT` timers, non-blocking `EINPROGRESS`, strict `POLLOUT`, connected UDP, `/etc/hosts`, CNAME DNS + 16-entry TTL cache, `/etc/resolv.conf` | `m68k_kernel/net/tcpip_stack.c` |
| Web Format DataTypes | 13 clean-room ROM DataTypes: `HTML`, `CSS`, `JavaScript`, `JSON`, `XML`/RSS/Atom, `SVG`/`SVGZ`, `WOFF`, `WOFF2`, `Ogg`, `WebM`, `Brotli`, `WASM`, `MHTML` | `kickstart/libs/datatypes_web.c`, `SYS:Devs/DataTypes/`, `SYS:Classes/DataTypes/` |
| Downloads Folder | Dedicated desktop `Downloads` drawer (default `SYS:Downloads`) + `SYS:Prefs/Downloads` (`DownloadsPrefs`, IFF `FORM PREF / DNLD`) with relocate & move-existing | `workbench/prefs/wb_prefs.c`, `workbench/desktop/workbench_desktop.c` |

---

## 2. Upstream C Libraries Ported into `build/m68k-sysroot`

Built reproducibly via `bash posix_gnu/recipes/build_web_sysroot.sh` (static `.a` libs, CLI binaries dynamically linked against `glibc 2.39` so `getaddrinfo()` loads `libnss_files.so.2` / `libnss_dns.so.2` cleanly):

| Library | Version | Role | Installed Artifacts |
|---|---|---|---|
| **mbedTLS** | `3.6.2` | TLS 1.2 + TLS 1.3, ALPN, SNI, PSA Crypto | `libmbedtls.a`, `libmbedx509.a`, `libmbedcrypto.a`, `/etc/ssl/certs/ca-certificates.crt` |
| **Brotli** | `1.1.0` | RFC 7932 HTTP & WOFF2 compression | `libbrotlicommon.a`, `libbrotlidec.a`, `libbrotlienc.a`, `/usr/bin/brotli` |
| **nghttp2** | `1.64.0` | HTTP/2 framing & HPACK | `libnghttp2.a` |
| **libcurl** | `8.11.1` | HTTP/1.1, HTTP/2, HTTPS, Brotli/gzip, redirects, WebSockets (`ws://`/`wss://`) | `libcurl.a`, `/usr/bin/curl` |
| **Lexbor** | `2.4.0` | HTML5 & CSS3 parser | `liblexbor_static.a` |
| **libpng** | `1.6.44` | PNG decoder | `libpng16.a` |
| **libjpeg-turbo** | `3.0.4` | JPEG decoder (portable C) | `libjpeg.a` |
| **libwebp** | `1.4.0` | WebP decoder | `libwebp.a`, `libsharpyuv.a` |
| **FreeType** | `2.13.3` | TTF, OTF, WOFF, WOFF2 text rasterization (zlib + png + brotli) | `libfreetype.a` |
| **QuickJS-NG** | `0.8.0` | ES2023/ES2024 JavaScript engine (`DOM`, `fetch`, `WebSocket`, `WebAssembly`) | `libqjs.a`, `/usr/bin/qjs` |
| **Wasm3** | `0.5.0` | WebAssembly `.wasm` interpreter (big-endian MC68060) | `libm3.a`, `/usr/bin/wasm3` |
| **Lua** | `5.4.7` | `<script type="text/lua">` + CLI scripting | `liblua.a`, `/usr/bin/lua`, `/usr/bin/luac` |
| **NanoSVG** | `master` | Vector `<svg>` rasterizer headers | `/usr/include/nanosvg/{nanosvg,nanosvgrast}.h` |

---

## 3. CLI Usage

```text
AmigaWeb [--url <url>] [--insecure] [--open-devtools] [--download <url>] [--dump-dom] [--hold-ms <ms>]
DownloadsPrefs [SHOW | SET <dir> [MOVE] | RESET]
Downloads
curl -k https://example.com/
brotli -d < file.br
qjs -e "console.log(6*7)"
wasm3 SYS:Samples/Web/sample.wasm --func add 20 22
lua -e "print(2^10)"
```

---

## 4. Downloads Relocation & NDK Integration

- Default folder: `SYS:Downloads` (POSIX `/sys/Downloads`).
- `DownloadsPrefs` persists `wb_downloads_prefs_t` to `ENV:Sys/downloads.prefs` and `ENVARC:Sys/downloads.prefs` using IFF `FORM PREF / DNLD`.
- Moving via `DownloadsPrefs SET RAM:MyDownloads MOVE` creates the target directory, moves existing user files (preserving `README.txt`), updates the desktop `Downloads` icon target, and updates `amiga_downloads_get_dir()` immediately for `AmigaWeb` and NDK apps.
- See `SYS:NDK/Examples/AmigaOS68k/10_wb_surface_demo.c` for a minimal POSIX-hybrid example using `amiga_wb_win_open/blit/poll_event/close` and `amiga_downloads_get_dir`.
