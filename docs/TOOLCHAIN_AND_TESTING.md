# Toolchain, FlexCat & Testing Guide

> **Branding & Compatibility:** Displayed as **Ai XBench 64 v0.7** (desktop), **Ai X Rom v.07** (ROM/kernel), and **Ai X Shell** (CLI/Shell). Compatible with Workbench 3.1/3.2, Kickstart 3.1/3.2, and AmigaDOS; all system components and queried version numbers report as Workbench/Kickstart 3.1/3.2 for compatibility.

## GNU GCC 13.3.0 (`m68k-linux-gnu-gcc`) + `ndk-gcc`

Classic Amiga NDK 3.2R4 `inline/*.h` headers relied on Bebbo's GCC 6 `__asm("reg")` function-pointer casts, which upstream GCC 13.3.0 rejects (and `%a6` is reserved as frame pointer). AmigaOS68k regenerates all `Include_H/inline/*.h`, `proto/*.h`, and `Include_I/lvo/*_lib.i` directly from `SFD/*.sfd` to call our clean-room MC68060 assembly trampoline `__amiga_lvo_call()`.

### Building AmigaDOS Hunk Executables

```sh
# Native inside AmigaOS68k shell:
ndk-gcc -o RAM:app app.c

# Cross-compiling on Linux host:
./ndk/tools/ndk-gcc --ndk=build/linux-full/ndk_stage \
                    --cc=m68k-linux-gnu-gcc \
                    --elf2hunk=build/linux-full/elf2hunk \
                    -o app app.c
```
Under the hood `ndk-gcc`:
1. Compiles with `-m68060 -Os -ffreestanding -fno-pic -fno-pie -fno-common -fno-stack-protector -nostdlib`.
2. Links with `-Wl,-q -T amiga_hunk.ld crt0_amiga.o ... -lamiga -lgcc`.
3. Runs `elf2hunk` to emit a clean AmigaDOS Hunk file (`HUNK_HEADER` `0x000003F3`, `HUNK_CODE`, optional `HUNK_DATA`/`HUNK_BSS`, `HUNK_RELOC32`, `HUNK_END`).

### Building Hybrid POSIX + AmigaOS Executables

```sh
ndk-gcc --posix -o app_hybrid app_hybrid.c
```
Links against glibc 2.39 and `libamiga_elf.a` (routing `__amiga_lvo_call()`, `amiga_open_library()`, `amiga_dt_probe()`, `amiga_mount_container()`, `amiga_unmount_container()` through syscall `#499`).

### Expanded NDK Support Archives & 3rd-Party Clean-Room Headers

`ndk-gcc` links clean-room archives staged in `SYS:NDK/Lib/`:
- `libamiga.a` / `libamiga_elf.a` — Exec/BOOPSI/MUI/Hook/Rand/list support + POSIX syscall bridge
- `libauto.a` — automatic open/close helpers for standard & 3rd-party Amiga libraries
- `libnix_amiga.a` — AmigaDOS <-> POSIX path conversion & break/abort shims
- `libclassact.a` / `libmui.a` — clean-room ClassAct & MUI object construction helpers

Clean-room reference headers in `SYS:NDK/Include_H/libraries/`: `reqtools.h`, `xpk.h`, `powerpacker.h`, `openurl.h`, `identify.h`, `triton.h`, `gtlayout.h`, `guigfx.h`, `render.h`, `classact.h`, `classact_compat.h`, `toolbar.h`, `Picasso96.h`, `warp3d.h`, `poseidon.h`, `amigasoundfx.h`, `amigavector.h`, plus full canonical `mui.h`.

### GNU 13.3.0 & Pascal Language Matrix

| Language | On-Guest Native (MC68060) | Host Cross (`m68k-linux-gnu-*`) | Notes |
|----------|---------------------------|----------------------------------|-------|
| C | `gcc` (13.3.0) | `m68k-linux-gnu-gcc` | Full glibc 2.39 + `ndk-gcc` Hunk |
| C++ | `g++` (13.3.0) | `m68k-linux-gnu-g++` | Full libstdc++ |
| Fortran | `gfortran` (13.3.0) | `m68k-linux-gnu-gfortran` | Native FPU |
| Objective-C | `gcc -x objective-c` (13.3.0) | `gobjc-13-m68k-linux-gnu` | Installed via Canadian-cross `cc1obj` + `libobjc` |
| Objective-C++ | `g++ -x objective-c++` (13.3.0) | `gobjc++-13-m68k-linux-gnu` | Installed via Canadian-cross `cc1objplus` + `libobjc` |
| Modula-2 | Host-cross only | `gm2-13-m68k-linux-gnu` | GCC 13.3.0 upstream `gm2-libs/config-host` omits `--host` on Canadian-cross |
| Ada | Host-cross only | `gnat-13-m68k-linux-gnu` | Available for host->m68k cross builds |
| D / Go | Not ported | Not ported | `libphobos` / `libgo` unsupported on `m68k-linux-gnu` in GCC 13 |
| Pascal / BP7 | `bpc` / `tpc` / `fpc` / `bp` / `fp` | — | Clean-room Borland Pascal 7 w/ Objects + Free Pascal |
| Tools | `as`, `ld` (2.42), `gdb` (14.2), `amigaconv`, `AiXDev`, `BP7IDE` | Binutils 2.42 | Non-destructive legacy Amiga C/C++ importer |

## `FlexCat` Localization Workflow

Our clean-room `FlexCat` (`SYS:NDK/Tools/FlexCat` and `C:FlexCat`, MSVC C11 compatible on host) uses all 35 `.sd` templates installed in `NDK:FlexCat/`:

```sh
# Generate C header, C source, and binary IFF FORM CTLG catalog:
FlexCat demo.cd demo_de.ct CATALOG=Catalogs/deutsch/demo.catalog \
        demo_strings.h=NDK:FlexCat/C_h.sd \
        demo_strings.c=NDK:FlexCat/C_c.sd

# Generate a blank translator .ct template:
FlexCat demo.cd NEWCTFILE=demo_template.ct
```

## Build & Verification Suite

### Host Unit Tests & MSVC C11 Compatibility

```sh
cmake --build build/linux-full -j4
ctest --preset linux-full --output-on-failure
./scripts/test_msvc_compat.sh
```
Checks performed:
- `mc68060_cpu_fpu_mmu` — MC68060 core, FPU80, MMU
- `mc68060_jit_equiv_and_bench` — x86_64 JIT equivalence
- `multifs_and_partitions` — GPT, MBR, RDB, PFS3, OFS/FFS (`T_LIST`), ISO9660+Joliet, FAT/exFAT/NTFS/ext/HFS+
- `workbench_subsystems` — 4 font engines, icons, layers, PDF printer, modern image/audio/video/archive/disk-image DataTypes & round-trips
- `tcpip_bsdsocket_stack` — TCP/IP stack
- `test_msvc_compat.sh` — `clang -std=c11 -fms-compatibility -Werror=vla` across CPU, FS, WB, NET, and NDK (`elf2hunk.c`, `flexcat.c`)

### ROM Section Budgets

Always inspect after Kickstart/kernel changes:
```sh
m68k-linux-gnu-size -A build/linux-full/kickstart31.elf
```
- `.extrom < 900 KiB` (1,024 KiB extended ROM at `0x00E00000`; infrequent/optional modules live in `SYS:Modules/` or `LIBS:` and load on demand via `ramlib` or `LoadModule AUTO`)
- `.text < 460 KiB` (hard ROM cap 512 KiB)
- `.data + .bss < 1,400 KiB`

### Live QEMU Verification

```sh
./scripts/test_audio_qemu.sh
./scripts/test_amiga_libs_qemu.sh
./scripts/test_amiga_wb_apps_qemu.sh
./scripts/test_mui_qemu.sh
python3 scripts/test_aminet_apps_qemu.sh
```
`scripts/test_aminet_apps_qemu.sh` downloads 6 unmodified m68k Aminet binaries into `/tmp/aminet_probe/` (never committed to git), stages them on a 64 MiB FAT32 volume (`DF1:` / `AMINET`), and verifies `lha.run` + `lha_68020`, `UnZIP552`, `IntuiMines`, `KingCalc`, `IntuiCalc_E` (+ disk-loaded `mtool.library`), and `muicalc` (`MUI_Calc125`) natively in a single session with 0 `[68060 MMU FAULT]`.

### Wave 4 Expanded Aminet Compatibility Suite

```sh
python3 scripts/test_aminet_expanded_qemu.sh --group cli
python3 scripts/test_aminet_expanded_qemu.sh --group gui
python3 scripts/test_aminet_expanded_qemu.sh --only LZX,PhxAss,RJGet
python3 scripts/test_aminet_expanded_qemu.sh --group all --include-ixemul
```

`scripts/test_aminet_expanded_qemu.sh` downloads unmodified m68k Aminet archives on demand into `/tmp/aminet_expanded_probe/` (never committed to git), stages them with synthetic fixtures (`README_TEST.txt`, `SAMPLE.bin`, `hello_phx.asm`, `test_img.ilbm/png/gif`, `sample.wav`, `test.mod`, `mandel.iff`, `lzx.keyfile`) onto a 128 MiB FAT32 image (`/tmp/aminet_expanded_disk.img`, label `AMINEXP`, attached as `DF1:`), and isolates each GUI app in a fresh QEMU session. A local HTTP server on `127.0.0.1` (`10.0.2.2` in guest) serves `RJGet`/`Wget` round-trip tests.

#### Verified Results Matrix (x64, MC68060 + JIT)

| Suite | App | Result | MMU Faults | Observed Behavior |
|-------|-----|--------|------------|-------------------|
| Wave 1 | `lha.run` + `lha_68020` | PASS | 0 | Single-session self-extract, list, extract |
| Wave 1 | `UnZIP552` | PASS | 0 | Single-session version + unzip round-trip |
| Wave 1 | `IntuiMines` | PASS | 0 | Full 30×15 minefield, smiley, status text |
| Wave 1 | `KingCalc` | PASS | 0 | Full GadTools calculator window |
| Wave 1 | `IntuiCalc_E` | PASS | 0 | Full scientific calculator (`mtool.library`) |
| Wave 1 | `MUI Calc` (`muicalc`) | PASS | 0 | Full MUI window (`wait_s=6.0` cold-JIT redraw) |
| Wave 3 | `Scout` | PASS | 0 | Full `SCOUT [OS3/68k]` MUI main window (29 buttons + `NListtree.mcc`) |
| Wave 3 | `AWeb32Demo` | RUN | 0 | ReAction `3.2DEMO` splash, `unimp=0`, `fail_open=False` |
| Wave 4 CLI | `LZX 1.21` + `UNLZX` | PASS | 0 | Archive create/extract round-trip (freeware keyfile) |
| Wave 4 CLI | `Zip 2.2` | PASS | 0 | Zip create + integrity test (`-T`) |
| Wave 4 CLI | `AGrep 2.04` | PASS | 0 | Exact & approximate search |
| Wave 4 CLI | `PhxAss 4.40` | PASS | 0 | Assembles & runs `hello_phx.asm` (`PHXASS_NATIVE_OK`) |
| Wave 4 CLI | `DiskSpeed 4.2` | PASS | 0 | Benchmarks `RAM:` cleanly |
| Wave 4 CLI | `Play16 1.10` | PASS | 0 | `WAV` -> `8SVX` conversion via `audio.device` |
| Wave 4 CLI | `RJGet 1.0` | PASS | 0 | Live HTTP fetch from `10.0.2.2` (`AIX_AMINET_HTTP_OK`) |
| Wave 4 GUI | `HippoPlayer v2.45` | PASS | 0 | Full GUI window (hippo mascot, transport bar, `00:00`, `RC=0`) |
| Wave 4 GUI | `JanoEditor` | RUN | 0 | Opens window and renders `README_TEST.txt` |
| Wave 4 GUI | `FileX 2.7 (68060)` | RUN | 0 | Opens window + screen title (`RC=0`, interior blank at 6s) |
| Wave 4 GUI | `Mandelbrot!` | RUN | 0 | Opens 320×200 custom screen |
| Wave 4 GUI | `SameGame` | RUN | 0 | Opens window with `0  0  0` footer (blank tile area) |
| Wave 4 GUI | `PicShow` | RUN | 0 | Opens `"Initialization failed"` requester cleanly |
| Wave 4 GUI | `ADoom 1.4` | RUN | 0 | Completes `Z_Init` (5 MB) -> `W_InitFiles: no files found` |
| Wave 4 GUI | `DOpus4`, `MysticView`, `MuchMore`, `AmiChess`, `Visage` | RUN | 0 | Run/exit without MMU faults (no main window rendered in probe) |

#### AmigaOS 3.1/3.2 ABI & MC68060 JIT Coherence Fixes (This Wave)

1. **BOOPSI Hook Register ABI trampoline** (`kickstart/libs/lvo_trampolines.S`, `kickstart/libs/boopsi_core.c`) — `boopsi_c_hook_entry` converts `a0/a2/a1` to C stack args via `h_SubEntry`.
2. **`NList.mcc` / `NListview.mcc` version attrs** (`kickstart/libs/mui_mcc.c`) — report `MUIA_Version=20`, `MUIA_Revision=121` for disk-loaded `NListtree.mcc`.
3. **`dos_VFPrintf` `RawDoFmt` ABI** (`kickstart/libs/dos_lib.c`) — 16-bit BE WORDs for `%d/%i/%u/%x/%X/%c` (unless `l`), 32-bit LONGs for `%s/%b/%p/%l*`.
4. **`dos_list_ent_t` layout & `fl_Volume`** (`kickstart/libs/dos_lib.c`) — `dol_Misc[6]` (NDK offset 40 for `dol_Name`), `ID_FFS_DISK`, persistent volume entries, populated `lk->fl_Volume`.
5. **`dos_CreateNewProc` NDK `NP_*` tags & per-process CLI/HomeDir** (`kickstart/libs/dos_lib.c`) — exact `<dos/dostags.h>` tag IDs (`NP_Dummy = 0x800003E8U`) plus `dos_current_proc()` scoping.
6. **`audio.device` `CMD_WRITE` / `ADCMD_ALLOCATE`** (`kickstart/libs/sys_libs_devices.c`) — removed `io_Actual` overwrite and added `ADCMD_ALLOCATE` on open.
7. **Colon-prefixed library probing** (`m68k_kernel/sched/exec_core.c`) — `exec_open_library()` probes explicit device/assign paths (e.g. `DOpus:libs/dopus.library`) and `LIBS:<base>`.
8. **`WFLG_GIMMEZEROZERO` `RastPort` origin** (`kickstart/libs/intuition_lib.c`) — offsets `OriginX/Y` by `BorderLeft/BorderTop` on open, move, and resize.
9. **Window extension flag isolation** (`kickstart/include/intuition/intuition.h`) — moved `WFLG_ICONIFY..WFLG_WINDOWMENU` to `0x01000000U..0x10000000U` so they do not collide with NDK `WFLG_RMBTRAP`, `WFLG_NOCAREREFRESH`, `WFLG_NW_EXTENDED`, or `WFLG_SUPER_BITMAP`.
10. **Detached background process scheduling** (`workbench/desktop/workbench_desktop.c`, `m68k_kernel/posix/posix_loaders.c`) — added `exec_yield()` in the desktop main loop and `cli_Module` detach handoff in `hunk_amiga_exec()`.
11. **MC68060 x86_64 JIT + ATC cache coherence** (`m68k_kernel/sched/exec_core.c`, `m68k_kernel/posix/posix_loaders.c`) — flush JIT (`KPV_CPUCTL_FLUSH = 3U`) on `hunk_parse_buf_at()`, `hunk_load_library_at()`, `exec_make_library()`, `exec_cache_clear_u()`, and `SYS_CACHEFLUSH` so `ExecPool` reuse never executes stale JIT blocks.
12. **`dos_CurrentDir()` lock reuse & table sizing** (`kickstart/libs/dos_lib.c`) — reuse matching `pr->pr_CurrentDir` lock and raise `DOS_MAX_FHS`/`DOS_MAX_LOCKS` from `48` to `128`.

#### Known Gaps

- **`BZip2` (`bzip2_68k` v0.9.5d, vbcc 0.7):** Times out with `faults=0` and no stdout output.
- **`ApfelKiste` (`Apfelkiste030`, 1991):** Faults at `pc=0x00f80e96` (`k68_strlen`, `fa=0x2f0000d0`) after `cback.o` detach (bundles legacy `iff.library`/`color.library`).
- **`Gzip` / `Wget` (`--include-ixemul`):** Require full upstream Geek Gadgets `ixemul.library` v48+ (direct negative vectors past `-1008`).

And VM image outputs produced in `build/linux-full/`:
- `AmigaOS68k-AmigaDOS-USB.img` (GPT UEFI bootable USB image)
- `AmigaOS68k-Workbench32.{ova,vdi,-VBoxVM.zip}` (VirtualBox)
- `AmigaOS68k-Workbench32.{iso,-VMware.zip,qcow2}` (Live ISO, VMware, QEMU)
