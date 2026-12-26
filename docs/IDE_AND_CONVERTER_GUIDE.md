# AiXDev 1.0 — Unified GNU & Pascal IDE + Legacy Amiga C/C++ Converter

`AiXDev` (`/usr/bin/aixdev`, `SYS:Tools/AiXDev`) integrates single-file and multi-file project development using the window-attached menu and icon toolbar library. **`BP7IDE` remains installed alongside `AiXDev`** and is directly accessible from the toolbar and `Tools` menu.

## Supported Languages (Syntax Highlighting & Build)

- **C** (`.c`, `.h`) — `gcc`
- **C++** (`.cpp`, `.cc`, `.cxx`, `.hpp`) — `g++`
- **Pascal / Borland Pascal 7** (`.pas`, `.pp`, `.inc`) — `bpc` / `fpc`
- **Fortran** (`.f`, `.f90`, `.f95`) — `gfortran`
- **Objective-C / Obj-C++** (`.m`, `.mm`) — `gcc -x objective-c` / `g++ -x objective-c++`
- **Modula-2** (`.mod`, `.def`) — `gm2`
- **Ada** (`.adb`, `.ads`) — `gnatmake`
- **M68k Assembly** (`.s`, `.asm`)
- **Makefile** (`Makefile`, `SMakefile`, `LMKFile`, `.mk`)
- **ARexx** (`.rexx`, `.rx`)

## Legacy Amiga C/C++ Converter (`amigaconv`)

Auto-detects and converts projects from:
1. **Lattice C** (`LMKFile`, `LC.opt`)
2. **SAS/C & C++** (`SMakefile`, `SCOPTIONS`)
3. **HiSoft C/C++** (`*.hpr`)
4. **StormC** (`*.storm`, `*.¶`)
5. **VBCC** (`vc` Makefiles, `__reg("d0")`)
6. **Maxon C/C++** (`*.mcp`, `*.project`)
7. **Older Amiga GCC** (2.95/3.4 `-noixemul` Makefiles)

Outputs non-destructively into a target folder containing:
- `amiga_legacy_compat.h` (safe GCC 13/glibc/libstdc++ compatible macros)
- `Makefile` (wired to `gcc`/`g++` + `-I/sys/NDK/Include_H -L/sys/NDK/Lib -lauto -lamiga`)
- `<name>.aixproj` (AiXDev project manifest)
- `CONVERSION_REPORT.txt`

Standalone CLI usage:
```
amigaconv --src <in_dir> --out <out_dir> [--toolchain auto|lattice|sasc|hisoft|stormc|vbcc|maxon|oldgcc] [--name <proj>]
```

## ARexx Port (`AIXDEV`)

- `OPEN <file>`
- `OPEN_PROJECT <proj.aixproj>`
- `IMPORT "<src_dir>" "<out_dir>" [toolchain]`
- `COMPILE` / `BUILD` / `STATUS` / `QUIT`
