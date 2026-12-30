# AmI x64 v0.7 (AmI x64 Rom v.07 / AmI x64 Shell)

> **Branding & Compatibility:** Displayed as **AmI x64 v0.7** (desktop), **AmI x64 Rom v.07** (ROM/kernel), and **AmI x64 Shell** (CLI/Shell). Compatible with **Workbench 3.1/3.2**, **Kickstart 3.1/3.2**, and **AmigaDOS**; all system components and queried version numbers report as Kickstart `40.68` / Workbench `40.42` for full native software compatibility.

> **Source-Only GitHub Repository:** This GitHub repository contains **source code, headers, build scripts, tests, and documentation only**. Prebuilt bootable images (USB, ISO, VDI, OVA, VBoxVM, VMware, QCOW2), the bundled **Windows QEMU test ZIP (`AmigaOS68k-Workbench32-Windows-QEMU.zip`)**, and source archives are published on Google Drive (**AmI x64** release folder).

Clean-room dual-kernel **MC68060 + x86_64 UEFI** operating system combining an AmigaOS 3.1/3.2-compatible Exec/Kickstart/Intuition/AmigaDOS environment with a native MC68060 POSIX `glibc 2.39` runtime (**128/128** dynamic, **127/127** static compliance tests passing).

---

## Edition / Fork Family

| Repository | Target Architecture | Primary Output |
|---|---|---|
| **[KarlSheldon/AI-X](https://github.com/KarlSheldon/AI-X)** *(this repo)* | x86_64 UEFI PC, QEMU, VirtualBox, VMware | USB `.img`, Live `.iso`, `.vdi`, `.ova`, `-VBoxVM.zip`, `-VMware.zip`, `.qcow2`, **Windows QEMU `.zip`** |
| **[KarlSheldon/Ai-X-Mac](https://github.com/KarlSheldon/Ai-X-Mac)** | Apple Silicon AArch64 (M4 / M5 / M6) | `BOOTAA64.EFI`, `ukernel_arm64.elf`, `Ai-X-Mac-UEFI-ARM64.img` |
| **[KarlSheldon/Ai-XPi](https://github.com/KarlSheldon/Ai-XPi)** | Raspberry Pi 5 (BCM2712 Cortex-A76) | Ready-to-flash `Ai-XPi-RPi5-SD.img`, `kernel_2712.img`, `BOOTAA64.EFI`, `ukernel_rpi5.elf` |
| **[KarlSheldon/Ai-X-Web](https://github.com/KarlSheldon/Ai-X-Web)** | Browser WebAssembly / JS / HTML5 | Static deployable `web/` (`aixweb.wasm`, `amigasys_web.img`, `index.html`, `serve.py`) |

---

## Included Applications & Subsystems

### Core OS & Kernel (`AmI x64 Rom v.07`)
- **MC68060 CPU/FPU/MMU + x86_64 JIT Recompiler:** Clean-room 68060 core with soft 80-bit FPU, F-line emulation, paged MMU, and dynamic x86_64 JIT arena.
- **`SetCPU` Profiles:** Switch CPU/cache/FPU/MMU behavior for `68000`–`68060` legacy software compatibility.
- **Memory & Storage:** Extended PC RAM (`PV_HMEM`) with 2032 MiB bank switching, `RAD0:`–`RAD3:` high-mem RAM drives, PFS3/OFS/FFS/FAT/exFAT/NTFS/ext/HFS+/ISO9660 support, xHCI/AHCI/NVMe block caching with 256 KiB adaptive read-ahead.
- **Drivers & Security (`.kmod`):** 7 dynamically loaded ELF64 kernel modules (`sample_drv`, `gfx_rtg` ShadowFB+`movntiq` PAT-WC, `gpu_intel`, `gpu_amd`, `gpu_nvidia`, `audio_ac97`, `printer_spool`).
- **Wireless, Bluetooth & Host Bridge:** Clean-room IEEE 802.11i **WPA/WPA2** crypto engine (SHA-1/PBKDF2/PRF-512/AES-128-CCMP/4-Way handshake), **Bluetooth L2CAP + HIDP**, and supervised **`x86Apps`** cross-CPU host bridge (`webhelper.x64` etc., unauthorized by default until approved).

### Desktop & Shell (`AmI x64 v0.7` / `AmI x64 Shell`)
- **13-Theme Live Engine:** `wb13`, `wb20`, `wb31`, `wb4`, `mac7`, `aqua`, `macos`, `win95`, `winxp`, `win11`, `beos`, `next`, `gem` (ARexx-switchable live via `REXX:theme_switch.rexx`).
- **9 Clean-Room Icon Sets:** Switchable via `SYS:Prefs/IconSets` and `ICONSET` CLI (`OS1.3`, `OS2.0`, `OS3.2`, `OS4`, `Mac`, `Windows`, `BeOS`, `NeXT`, etc.).
- **Desktop Suite:** `AmiDock`, `MagicMenu` popup menus, `TaskManager` (titlebar CPU indicator + live process control), **16 Commodities**, **29+ Prefs editors** (incl. `DownloadsPrefs`, `DeviceSetup`, `Network`, `Bluetooth`, `Joypad`, `Shares`, `ScreenMode` 5s timeout test, `Font` AA/shadow toggles, `GDrivePrefs`), and `toolbar.library` v47.1 (window-attached menus & 4-edge icon toolbars).
- **Shell & Automation:** **107/107** AmigaDOS commands (incl. `ls` alias & `dir /w`), **ARexx 1.15** (20 resident + 14 POSIX ELF ports).

### Internet, Web & Productivity Suite
| Application | Binary / Path | Description |
|---|---|---|
| **`AmigaWeb 2.0`** | `/usr/bin/amigaweb` | Tabbed HTTPS browser (`https://www.google.com/` default). Powered by 13 upstream C libs (`mbedTLS 3.6.2`, `Brotli`, `nghttp2`, `libcurl 8.11.1`, `Lexbor 2.4.0`, `libpng`, `libjpeg-turbo`, `libwebp`, `FreeType 2`, `QuickJS-NG`, `Wasm3`, `Lua 5.4.7`, `NanoSVG`). Features CSS2.1/3 engine (`@media`, `@supports`, `@layer`, scoped `:root`/`html`/`body` `var()`), >2-class & multi-attr selector guards, IFC/Flexbox/CSS Grid/Float/2-pass Table layout, lazy 8-face FreeType + 256 KiB glyph cache, in-memory GIF/BMP/ICO/`data:image/` decoders, zero-syscall `aw_fast_ascii.h` (22.4× faster DOM walk), HTTP/1.1 keep-alive + cross-origin prefetch, and DevTools (Console/Network/Memory + `RAD:` cache). |
| **`AminetSearch 1.0`** | `/usr/bin/aminetsearch` | GUI package search across all 17 Aminet sections; view readmes, download, unpack, and export sources straight into `AmI x64 Dev` via ARexx. |
| **`AmiWork`** | `/usr/bin/amiwork` | Productivity suite launcher & GitHub helper hub (`AMIWORK.1`). |
| **`AmigaFTP60`** | `/usr/bin/amigaftp60` | Dual-pane `768×512` GUI FTP client (`SYS:`/`RAM:`/`GDRIVE:`/`DL:`, PASV, BIN/ASC). |
| **`AmiTelnet`** | `/usr/bin/amitelnet` | Native GUI + CLI Telnet client (`AMITELNET.1`). |
| **`AmigaWebIRC`** | `/usr/bin/amigawebirc` | TLS-capable IRC client GUI (`AMIGAWEBIRC.1`). |
| **`AmiJS`** | `/usr/bin/amijs` | MuJS 1.3.12 JavaScript CLI + GUI interpreter. |
| **`AmigaMarkdown`** | `/usr/bin/amigamarkdown` | Markdown viewer & `--to-html` converter (`AMIGAMD.1`). |
| **`AmigaJSON`** | `/usr/bin/amigajson` | Syntax-colored JSON viewer & strict CLI validator/formatter (`AMIGAJSON.1`). |
| **`GDRIVE:`** | `/usr/sbin/gdrived` | Native Google Drive volume mount (`GDRIVE:`, `GD0:`) + `GDrivePrefs`. |
| **`AmigaPDF 2.0`** | `/usr/bin/amigapdf` | Modern GUI + CLI PDF 1.4 viewer with `toolbar.library` menus, TrueType/AFM proportional typography, 4-way rotation (`0°/90°/180°/270°`), 25–400% zoom, 1-Up/2-Up spread, Light/Sepia/Night modes, bookmarks, clickable `/Link` annotations, search highlighting, and print preview. |
| **`AmI x64 Help 1.0`** | `/usr/bin/aixhelp` | Unified searchable PDF Help Center indexing all 10 manuals in `SYS:Documentation/PDF/`. |

### Development Suites & Compatibility Libraries
| Tool / Suite | Binary / Location | Description |
|---|---|---|
| **GNU 13.3.0** | `/usr/bin/gcc`, `g++`, `gfortran` | Native MC68060 C, C++, Fortran, Objective-C, Objective-C++ (`libobjc`), binutils, GDB, `glibc 2.39` (**128/128** dynamic, **127/127** static compliance tests). |
| **`AmI x64 Dev 1.0`** | `/usr/bin/aixdev` | Unified asynchronous GUI IDE (GNU + Pascal) with pop-up non-blocking compile dialog, project support, 10-language syntax highlighting, `toolbar.library` menus, and ARexx automation. |
| **`amigaconv`** | `/usr/bin/amigaconv` | Source/project converter for 7 legacy Amiga C/C++ toolchains: Lattice C, SAS/C & C++, HiSoft C/C++, StormC, VBCC, Maxon C/C++, and older GCC. |
| **`AmI x64 Asm 1.0`** | `/usr/bin/aixasm` | Full MC68060 assembly IDE: GUI editor, assembler, disassembler, debugger, profiler, monitor, hunk/hex/ASCII viewers, macros, 98 `.i` includes, 6 `.asm` examples, ARexx, and Google Gemini AI reference search. |
| **Borland Pascal 7 / FPC** | `bpc`, `tpc`, `fpc`, `bp` (`BP7IDE`) | Dual-target Pascal compiler & IDE with 45 SDK units, 14 includes, 2D/3D/sprite/sound/net/ARexx/print/scan/USB support. |
| **OS Libraries & Classes** | `SYS:Libs/`, `SYS:Classes/` | **85** FD modules / **1,201** LVOs, **43** standard `SYS:Libs/` files, **39/39** ReAction/BOOPSI classes, ClassAct 2.0/3.3, clean-room MUI 3.8/5 (**17** built-in MCCs incl. `Listtree.mcc`), **25** on-disk Aminet Hunk `.library` ports (incl. `wbstart`, `mpega`, StormMesa `agl`/`aglu`/`aglut`, `toolbar`, `classact`, `warp3d`, `amigavector`, `amigasoundfx`, `poseidon`, `ptreplay`, `powerpacker`, `xpkmaster`), **30/30** Exec devices, **18/18** DOS mount handlers, and **NDK 3.2R4**. |

### Media, Speech, Print/Scan & Demos
- **`MultiView` & 120 DataTypes (`v47.4`):** Including upgraded Web DataTypes (`datatypes_web.c`: HTML entities/tables/lists, CSS `@media`/`var`, strict JSON, XML/RSS CDATA, SVG alpha/transform/rounded rects/Bezier curves, MHTML Quoted-Printable, WOFF/WOFF2, Ogg/Opus, WebM/VP9, Brotli, Wasm).
- **Speech (`narrator.device`, `translator.library`, `SPEAK:`, `Say`):** Overhauled clean-room IEEE-754 **Klatt-80 5-formant cascade + 2-band parallel fricative/burst** synthesizer (16 kHz, Natural/Robotic/Manual modes, classic Amiga unspaced phonemes, 5.0 s / 80,000-sample `SPEAK:` buffer).
- **Graphics, Audio, Print & Scan:** AHI + Intel HDA / AC'97, USB-MIDI 1.0, Canon/HP/Epson printer & scanner suites (USB/Wi-Fi, eSCL/BJNP, PDF print requester).
- **Benchmarks & Demos:** `SysSpeed`, **`BoingBall`** (windowed Boing Ball demo), **`BOBsDemo`** (Amiga BOBs/Blitter demo), **`PascalSprites`** (compiled Pascal sprite demo + source `SYS:Demos/pascal_sprite_demo.pas`).

---

## Building from Source (Linux — Ubuntu 24.04)

### 1. Install Dependencies
```bash
sudo apt-get update && sudo apt-get install -y \
  cmake ninja-build clang lld nasm \
  gcc-m68k-linux-gnu binutils-m68k-linux-gnu \
  qemu-system-x86 qemu-utils ovmf \
  mtools dosfstools gdisk parted e2fsprogs ntfs-3g exfatprogs \
  zip python3 python3-pil poppler-utils
```

### 2. Configure & Build Full OS + Images
```bash
git clone https://github.com/KarlSheldon/AI-X.git AmigaDev
cd AmigaDev

# Generate all 10 PDF manuals + catalog.txt and verify via Poppler
python3 scripts/build_docs_pdf.py --verify

# Configure and build UEFI bootloader, ukernel, 7 .kmod drivers, Kickstart ROMs,
# AmigaDOS, Workbench, userland apps, USB image, VDI/OVA/VBoxVM, ISO/VMware/QCOW2
cmake --preset linux-full
ninja -C build/linux-full
```

### 3. Run Host Tests & Audits
```bash
ctest --test-dir build/linux-full --output-on-failure
bash scripts/test_msvc_compat.sh
bash scripts/test_amigawork_host.sh
python3 scripts/audit_ndk32_lvos.py
python3 scripts/audit_amigados.py
python3 scripts/audit_devices_handlers.py
python3 scripts/audit_prefs.py
python3 scripts/audit_arexx.py
python3 scripts/audit_wb_disk.py
python3 scripts/audit_pascal_sdk.py
```

### 4. Test in QEMU (Linux)
```bash
cp /usr/share/OVMF/OVMF_VARS_4M.fd /tmp/OVMF_VARS_test.fd
qemu-system-x86_64 -machine q35 -m 2048M -smp 4 \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
  -drive if=pflash,format=raw,file=/tmp/OVMF_VARS_test.fd \
  -vga std -device qemu-xhci,id=xhci \
  -device usb-kbd,bus=xhci.0 -device usb-tablet,bus=xhci.0 \
  -drive id=usb0,if=none,format=qcow2,snapshot=on,file=build/linux-full/AmigaOS68k-Workbench32.qcow2 \
  -device usb-storage,bus=xhci.0,drive=usb0 \
  -netdev user,id=net0 -device e1000e,netdev=net0 \
  -audiodev none,id=snd0 -device ich9-intel-hda -device hda-duplex,audiodev=snd0 \
  -serial stdio
```

---

## Windows Testing & Building

### Quick Testing on Windows (Bundled QEMU ZIP — No Install Required)
Download `AmigaOS68k-Workbench32-Windows-QEMU.zip` from the Google Drive **AmI x64** folder alongside the X64 images, extract it, and double-click **`run.bat`**.
- Optional flags: `run.bat --snapshot` (discard disk writes on exit), `run.bat --serial` (show serial console), `run.bat --mem 4096M`, `run.bat --whpx` (enable Windows Hypervisor acceleration with TCG fallback).

### Building with Visual Studio 2022 / 2026
See [`docs/BUILD_WINDOWS_VS.md`](docs/BUILD_WINDOWS_VS.md) for `vs2022-msvc-host` (native MSVC x64 host tests + Win64 JIT), `vs2022-clang-uefi`, and `vs2022-wsl-full` presets.

---

## PDF User Guides & Technical Reference Manuals (`docs/pdf/` & `SYS:Documentation/PDF/`)

1. [`01_AiX_ROM_and_Shell_Guide.pdf`](docs/pdf/01_AiX_ROM_and_Shell_Guide.pdf) — AmI x64 Rom v.07, Boot, MC68060, `SetCPU`, High-Mem/`RAD:`, Dual-ABI & AmI x64 Shell (107 AmigaDOS commands)
2. [`02_AiXBench_Desktop_and_Themes_Guide.pdf`](docs/pdf/02_AiXBench_Desktop_and_Themes_Guide.pdf) — AmI x64 v0.7 Desktop, 13-Theme Engine, AmiDock, 16 Commodities, 29+ Prefs & Toolbars
3. [`03_GNU_Compilers_and_NDK_Guide.pdf`](docs/pdf/03_GNU_Compilers_and_NDK_Guide.pdf) — GNU 13.3.0 (C/C++/Fortran/Obj-C/Obj-C++), Host Cross (M2/Ada), Binutils/GDB & NDK 3.2R4
4. [`04_Pascal_and_Editors_Guide.pdf`](docs/pdf/04_Pascal_and_Editors_Guide.pdf) — Borland Pascal 7 / Free Pascal, `BP7IDE`, 45 Units & All Text/Code Editors
5. [`05_AiXDev_IDE_and_Converter_Guide.pdf`](docs/pdf/05_AiXDev_IDE_and_Converter_Guide.pdf) — `AmI x64 Dev 1.0` Unified IDE & `amigaconv` (7 Legacy Amiga C/C++ Toolchains)
6. [`06_Internet_Web_and_AmigaWork_Guide.pdf`](docs/pdf/06_Internet_Web_and_AmigaWork_Guide.pdf) — `AmigaWeb 2.0`, `AminetSearch`, `AmiWork`, `AmigaPDF 2.0`, `AmI x64 Help 1.0`, `GDRIVE:` & Roadmap
7. [`07_System_Tools_Utilities_and_Media_Guide.pdf`](docs/pdf/07_System_Tools_Utilities_and_Media_Guide.pdf) — System Tools, Utilities, `Say` (Klatt-80 5-formant), `MultiView` & 120 DataTypes
8. [`08_Hardware_Graphics_Audio_Print_Scan_Guide.pdf`](docs/pdf/08_Hardware_Graphics_Audio_Print_Scan_Guide.pdf) — RTG, BOBs/Blitter, GPU Accel, AHI, USB-MIDI, Print/Scan, Install & VM Formats
9. [`09_Standard_Libraries_and_Devices_Reference.pdf`](docs/pdf/09_Standard_Libraries_and_Devices_Reference.pdf) — Standard AmigaOS 3.1/3.2 Libraries (85 FD / 1,201 LVOs), 39 ReAction Classes, MUI (17 MCCs) & 30 Devices
10. [`10_Custom_Libraries_Handlers_and_Extensions_Reference.pdf`](docs/pdf/10_Custom_Libraries_Handlers_and_Extensions_Reference.pdf) — Extension Libraries, `SYS_AMIGA_LVO`, 25 Aminet `.library` Ports, 18+ Handlers & 7 `.kmod`s
