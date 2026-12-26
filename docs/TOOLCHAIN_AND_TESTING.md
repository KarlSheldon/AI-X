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
`scripts/test_aminet_apps_qemu.sh` downloads 6 unmodified m68k Aminet binaries into `/tmp/aminet_probe/` (never committed to git), stages them on a 64 MiB FAT32 volume (`DF1:` / `AMINET`), and verifies `lha.run` + `lha_68020`, `UnZIP552`, `IntuiMines`, `KingCalc`, `IntuiCalc_E` (+ disk-loaded `mtool.library`), and `muicalc` (`MUI_Calc125`) natively with 0 `[68060 MMU FAULT]`.
And VM image outputs produced in `build/linux-full/`:
- `AmigaOS68k-AmigaDOS-USB.img` (GPT UEFI bootable USB image)
- `AmigaOS68k-Workbench32.{ova,vdi,-VBoxVM.zip}` (VirtualBox)
- `AmigaOS68k-Workbench32.{iso,-VMware.zip,qcow2}` (Live ISO, VMware, QEMU)
