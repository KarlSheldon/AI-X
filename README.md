# Ai XBench 64 v0.7 (Ai X Rom v.07 / Ai X Shell)

> **Branding & Compatibility:** Displayed as **Ai XBench 64 v0.7** (desktop), **Ai X Rom v.07** (ROM/kernel), and **Ai X Shell** (CLI/Shell). Compatible with **Workbench 3.1/3.2**, **Kickstart 3.1/3.2**, and **AmigaDOS**; all system components and queried version numbers report as Kickstart `40.68` / Workbench `40.42` for full native software compatibility.

Clean-room dual-kernel **MC68060 + x86_64 UEFI** operating system combining an AmigaOS 3.1/3.2-compatible Exec/Kickstart/Intuition/AmigaDOS environment with a native MC68060 POSIX `glibc 2.39` runtime, **GNU 13.3.0** toolchain, **Borland Pascal 7 / Free Pascal** SDK, **13-Theme Live Engine**, **AmigaWeb 1.5**, **AminetSearch 1.0**, **AiXDev 1.0** (+ 7-toolchain legacy converter `amigaconv`), **AmigaPDF 2.0**, and **AiXHelp 1.0**.

## Quick Highlights

- **Ai X Rom v.07 & Dual Kernel:** Clean-room MC68060 CPU/FPU/MMU + x86_64 JIT recompiler, `SetCPU` (`68000`–`68060` profiles), >4 GiB extended PC RAM with 2032 MiB bank switching & `RAD:`, 7 loadable `.kmod` drivers (incl. Intel/AMD/NVIDIA GPU acceleration + PAT-WC).
- **Ai XBench 64 v0.7 Desktop:** Live **13-Theme Engine** (`wb13`, `wb20`, `wb31`, `wb4`, `mac7`, `aqua`, `macos`, `win95`, `winxp`, `win11`, `beos`, `next`, `gem`), AmiDock, **16 Commodities**, **29 Prefs editors**, window-attached menus & 4-edge toolbars (`toolbar.library` v47.1).
- **Complete AmigaOS 3.1/3.2 Coverage:** **85** FD-mapped modules / **1,201** LVOs, **43** `SYS:Libs/`, **39/39** ReAction/BOOPSI classes, ClassAct 2.0/3.3, clean-room MUI 3.8/5, **19** on-disk Aminet Hunk `.library` ports (`libs/aminet/`), **30/30** Exec devices, **18/18** DOS mount handlers, **120** DataTypes, **107/107** AmigaDOS commands, **ARexx 1.15** (20 resident + 14 POSIX ELF ports).
- **Development Suites:** Native MC68060 **GCC 13.3.0** (`gcc`, `g++`, `gfortran`, `gcc -x objective-c`, `g++ -x objective-c++` + `libobjc`), **Borland Pascal 7 / Free Pascal** (`bpc`/`tpc`/`fpc`/`BP7IDE`, 45 units, 14 includes), **`AiXDev 1.0`** unified GUI IDE, **`amigaconv`** (Lattice, SAS/C, HiSoft, StormC, VBCC, Maxon, Older GCC), **NDK 3.2R4** + expanded archives (`libauto.a`, `libnix_amiga.a`, `libclassact.a`, `libmui.a`).
- **Internet, Productivity & Documentation:** **`AmigaWeb 1.5`** (default `https://www.google.com/`, TLS 1.3 + 30 CA roots, TCP/IP pipelining), **`AminetSearch 1.0`**, **`AmiWork`**, **`AmigaFTP60`**, **`AmiTelnet`**, **`AmigaWebIRC`**, **`AmiJS`**, **`GDRIVE:`** Google Drive connector, **`AmigaPDF 2.0`** (modern GUI + CLI PDF viewer), and **`AiXHelp 1.0`** (searchable PDF Help Center).

## PDF User Guides & Technical Reference Manuals (`docs/pdf/` & `SYS:Documentation/PDF/`)

All 10 manuals are generated deterministically as ISO 32000-1 PDF 1.4 documents with clickable Table of Contents links and `/Outlines` bookmarks via `python3 scripts/build_docs_pdf.py --verify`:

1. [`01_AiX_ROM_and_Shell_Guide.pdf`](docs/pdf/01_AiX_ROM_and_Shell_Guide.pdf) — Ai X Rom v.07, Boot, MC68060, `SetCPU`, High-Mem/`RAD:`, Dual-ABI & Ai X Shell (107 AmigaDOS commands)
2. [`02_AiXBench_Desktop_and_Themes_Guide.pdf`](docs/pdf/02_AiXBench_Desktop_and_Themes_Guide.pdf) — Ai XBench 64 v0.7 Desktop, 13-Theme Engine, AmiDock, 16 Commodities, 29 Prefs & Toolbars
3. [`03_GNU_Compilers_and_NDK_Guide.pdf`](docs/pdf/03_GNU_Compilers_and_NDK_Guide.pdf) — GNU 13.3.0 (C/C++/Fortran/Obj-C/Obj-C++), Host Cross (M2/Ada), Binutils/GDB & NDK 3.2R4
4. [`04_Pascal_and_Editors_Guide.pdf`](docs/pdf/04_Pascal_and_Editors_Guide.pdf) — Borland Pascal 7 / Free Pascal, `BP7IDE`, 45 Units & All Text/Code Editors
5. [`05_AiXDev_IDE_and_Converter_Guide.pdf`](docs/pdf/05_AiXDev_IDE_and_Converter_Guide.pdf) — `AiXDev 1.0` Unified IDE & `amigaconv` (7 Legacy Amiga C/C++ Toolchains)
6. [`06_Internet_Web_and_AmigaWork_Guide.pdf`](docs/pdf/06_Internet_Web_and_AmigaWork_Guide.pdf) — `AmigaWeb 1.5`, `AminetSearch`, `AmiWork`, `AmigaPDF 2.0`, `AiXHelp 1.0`, `GDRIVE:` & Roadmap
7. [`07_System_Tools_Utilities_and_Media_Guide.pdf`](docs/pdf/07_System_Tools_Utilities_and_Media_Guide.pdf) — All System Tools, Utilities, Disk/Font Tools & 120 DataTypes
8. [`08_Hardware_Graphics_Audio_Print_Scan_Guide.pdf`](docs/pdf/08_Hardware_Graphics_Audio_Print_Scan_Guide.pdf) — RTG, BOBs/Blitter, GPU Accel, AHI, USB-MIDI, Print/Scan, Install & VM Formats
9. [`09_Standard_Libraries_and_Devices_Reference.pdf`](docs/pdf/09_Standard_Libraries_and_Devices_Reference.pdf) — Standard AmigaOS 3.1/3.2 Libraries (85 FD / 1,201 LVOs), 39 ReAction Classes, MUI & 30 Devices
10. [`10_Custom_Libraries_Handlers_and_Extensions_Reference.pdf`](docs/pdf/10_Custom_Libraries_Handlers_and_Extensions_Reference.pdf) — New Extension Libraries, `SYS_AMIGA_LVO`, 19 Aminet `.library` Ports, 18+ Handlers & 7 `.kmod`s

## Release Images (`build/linux-full/`)

| File | Target |
|---|---|
| `AmigaOS68k-AmigaDOS-USB.img` | UEFI GPT bootable USB / raw HDD image |
| `AmigaOS68k-Workbench32.iso` | Hybrid UEFI Live ISO |
| `AmigaOS68k-Workbench32.vdi` | VirtualBox disk image |
| `AmigaOS68k-Workbench32.ova` | VirtualBox OVA appliance |
| `AmigaOS68k-Workbench32-VBoxVM.zip` | Ready-to-open VirtualBox VM package |
| `AmigaOS68k-Workbench32-VMware.zip` | VMware Workstation / Fusion / ESXi package |
| `AmigaOS68k-Workbench32.qcow2` | QEMU / KVM / Proxmox image |

## Building & Verifying

```bash
# Regenerate all 10 PDF manuals + catalog.txt and verify via Poppler
python3 scripts/build_docs_pdf.py --verify

# Configure & build full OS + userland + USB image (Linux)
cmake --build build/linux-full -j$(nproc)

# Host tests & static audits
ctest --test-dir build/linux-full --output-on-failure
bash scripts/test_msvc_compat.sh
python3 scripts/audit_ndk32_lvos.py
python3 scripts/audit_amigados.py
python3 scripts/audit_devices_handlers.py
python3 scripts/audit_prefs.py
python3 scripts/audit_arexx.py
python3 scripts/audit_wb_disk.py
python3 scripts/audit_pascal_sdk.py
```

For Windows Visual Studio 2022/2026 builds see [`docs/BUILD_WINDOWS_VS.md`](docs/BUILD_WINDOWS_VS.md).
