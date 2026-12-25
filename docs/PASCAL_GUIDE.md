# Borland Pascal 7.0 with Objects & Free Pascal Guide (MC68060)

AmigaOS68k includes a **100% clean-room native MC68060 Pascal toolchain** supporting both classic **Borland Pascal 7.0 with Objects** (`{$MODE TP}`) and modern **Free Pascal** (`{$MODE OBJFPC}{$H+}`), complete with dual execution backends (`-Tamiga` AmigaDOS Hunk and `-Tposix` ELF32), 16 standard/Turbo Vision/AmigaOS units, 4 example programs, and a classic Borland-blue Workbench GUI + VT100 `--tui` IDE (`bp` / `fp`).

## Toolchain Components

| Binary / Path | Purpose |
| --- | --- |
| `/usr/bin/bpc` (symlinks: `tpc`, `fpc`) | Clean-room native MC68060 Pascal compiler (`pascal/compiler/`) |
| `/usr/bin/bp` (symlink: `fp`, Workbench `BP7IDE`) | Classic Borland-blue Workbench GUI (`768×544` ARGB) + VT100 `--tui` IDE (`pascal/ide/`) |
| `/usr/share/bp7/lib/libbp7rtl_amiga.a` | Freestanding AmigaDOS Hunk runtime (Exec/DOS LVOs, zero `libgcc` dependencies) |
| `/usr/share/bp7/lib/libbp7rtl_posix.a` | POSIX / glibc 2.39 ELF32 runtime + `libamiga_elf.a` hybrid bridge |
| `/usr/share/bp7/units/*.pas` | 16 clean-room Pascal units (BP7, Turbo Vision & AmigaOS) |
| `/usr/share/bp7/examples/*.pas` | 4 ready-to-compile demonstration programs |
| `build/linux-full/bpc_host` | Host cross-compiler (`bpc_host -Tamiga` / `-Tposix`) for rapid CI/dev builds |

## Supported Language Features

- **Borland Pascal 7.0 (`{$MODE TP}`, default for `bpc`/`tpc`):**
  - `object` inheritance, VMT dispatch, `virtual` constructors/destructors/methods, `inherited`, `New(P, Init(...))` / `Dispose(P, Done)`
  - `ShortString` (`String[N]`), `set of Char`, variant `record` (`case ... of`)
  - Nested procedures/functions with static-link frame access
  - `inline($xx/$yy)` machine-code bytes and `asm ... end` MC68060 inline assembly blocks
  - Text file I/O (`Assign`, `Rewrite`, `Reset`, `Append`, `ReadLn`, `WriteLn`, `Close`)
- **Free Pascal (`{$MODE OBJFPC}{$H+}`, default for `fpc`):**
  - `class` types, `override`, `property` getters/setters, `is` / `as` RTTI checks
  - `AnsiString` reference-counted heap strings
  - Structured exceptions: `try ... except ... finally`, `raise`
  - `out` parameters, `generic` / `specialize` parameterized types
- **Preprocessor & Units:** `{$IFDEF}`, `{$IFNDEF}`, `{$ELSE}`, `{$ENDIF}`, `{$I include}`, `unit` / `interface` / `implementation` loader.
- **Native Codegen:** Direct MC68060 assembly emission (`.s`) with hardware FPU (`fsqrt.x`, `fsin.x`, `fcos.x`, `fetox.x`, `flogn.x`, `fatan.x`), assembled by `as -m68060` and linked either via `amiga_hunk.ld` + `elf2hunk` (`-Tamiga`, `--no-warn-rwx-segments`) or `ld --sysroot=...` (`-Tposix`).

> **Note on Hunk Purity:** `libbp7rtl_amiga.a` avoids 64-bit `libgcc` helpers (`fmt_int_dec()` and `fmt_double()` use pure 32-bit + native MC68060 FPU math), so AmigaDOS Hunk executables never pull `-fPIC` `.got`/`.got.plt` sections from the guest `libgcc.a` and emit zero `elf2hunk` warnings.

## Units (16 Files in `/usr/share/bp7/units/`)

- **Core RTL & BP7 Compatibility:** `System`, `SysUtils`, `Dos`, `Crt`, `Strings`, `Objects`
- **Turbo Vision:** `Drivers`, `Views`, `Menus`, `Dialogs`, `App`
- **Native AmigaOS68k:** `Exec`, `AmigaDOS`, `Intuition`, `Graphics`, `Workbench`

## Example Programs (`/usr/share/bp7/examples/`)

| File | Highlights |
| --- | --- |
| `hello_bp7.pas` | `{$MODE TP}` OOP (`TShape`/`TRectObj` VMT, `inherited`), `ShortString`, `set of Char`, variant `record`, nested proc, `inline($4E/$71)`, FPU math (`42.00`, `5.00`), `RAM:` / `/tmp` Text file I/O |
| `fpc_modern.pas` | `{$MODE OBJFPC}` `class`/`override`/`is`, `try..except..raise`, `generic TBox<T>` property |
| `tv_demo.pas` | Turbo Vision menu bar, status line, modal dialog, window, label & button |
| `amiga_native.pas` | Native AmigaDOS Hunk calling `PutStr`, `SysBase`/`AvailMem`, and `OpenLibrary('intuition.library')` |

## Command-Line Usage

```sh
# Check versions
bpc --version
fpc --version

# Compile & run BP7 AmigaDOS Hunk executable
bpc -Tamiga /usr/share/bp7/examples/hello_bp7.pas -o /tmp/hello_bp7
/tmp/hello_bp7

# Compile & run Free Pascal for both POSIX ELF32 and AmigaDOS Hunk
fpc -Tposix /usr/share/bp7/examples/fpc_modern.pas -o /tmp/fpc_modern
/tmp/fpc_modern
fpc -Tamiga /usr/share/bp7/examples/fpc_modern.pas -o /tmp/fpc_modern_hunk
/tmp/fpc_modern_hunk

# Compile Turbo Vision & native AmigaOS examples
bpc -Tamiga /usr/share/bp7/examples/tv_demo.pas -o /tmp/tv_demo
/tmp/tv_demo --demo
bpc -Tamiga /usr/share/bp7/examples/amiga_native.pas -o /tmp/amiga_native
/tmp/amiga_native
```

Key compiler options: `-Tamiga`, `-Tposix`, `-Mtp | -Mobjfpc | -Mdelphi`, `-Fu<dir>`, `-Fi<dir>`, `-d<SYM>`, `-o <file>`, `-FE<dir>`, `-S`, `-c`, `--use-gcc | -Cg`, `--cc=<bin>`, `-v`, `--version`.

## Classic Borland-Blue IDE (`bp` / `fp` / `BP7IDE`)

- Launches as a `96×34` (`768×544` client ARGB) Borland-blue (`#0000AA`) Workbench window via `amiga_wb_win_open()` using clean-room 8×16 ASCII + CP437 box-drawing glyphs (`bp_font_cp437.h`) with dirty-cell grid caching (`prev_grid`).
- **Dynamic RAM-scaled editor buffer:** `1024` lines (`LOW`), `4096` lines (`STD`), or `8192` lines (`HIGH`, `HMEM >= 1 GiB`) via `amiga_mem_query()`.
- **Full 10-menu BP7 bar:** `File`, `Edit`, `Search`, `Run`, `Compile`, `Debug`, `Tools`, `Options`, `Window`, `Help` — all with rendered drop-shadow dropdowns, mouse hit-testing, keyboard navigation, and dialogs (`Open`, `Save As`, `Find`/`Replace`, `Go to Line`, `Parameters`, `Evaluate`, `Watches`, `Call Stack`, `Breakpoints`, `Environment`/`Directories`, `System Memory`, `Help`/`About`).
- **Complete editor fixes:** visible block caret, `Enter` + auto-indent, `Backspace` line merge, `Delete`, `Tab` (2sp), `Home`/`End`/`PgUp`/`PgDn`, horizontal scroll, block selection (`Ctrl+K B/K`), clipboard (`Cut`/`Copy`/`Paste`/`Clear`), `Undo`, breakpoints (`Ctrl+F8`), error jump-to-line, `Window Zoom` (`F5`), and `Esc` closes menus/dialogs instead of exiting (`Alt+X` exits).
- **GCC compile backend & visual progress dialog:** `Compile -> Compile via GCC` (`Ctrl+G` or `--use-gcc`) assembles and links via `gcc -m68060`; every build presents a live centered progress dialog (`10% -> 22% -> 48% -> 72% -> 88% -> 100%`) plus `[BP-IDE-PROGRESS]` stage logs.
- Also supports headless/serial VT100 mode via `--tui` and opening any dropdown via `--open-menu <0..9>`:

```sh
bp /usr/share/bp7/examples/hello_bp7.pas
bp --open-menu 4 /usr/share/bp7/examples/hello_bp7.pas
bpc --use-gcc -Tamiga /usr/share/bp7/examples/hello_bp7.pas -o /tmp/hello_gcc
fp /usr/share/bp7/examples/fpc_modern.pas
bp --tui --compile /usr/share/bp7/examples/hello_bp7.pas
bp --compile --run --hold-ms 4000 /usr/share/bp7/examples/hello_bp7.pas
```

## Verification Suites

```sh
# Host cross-compile check (8/8: all 4 examples x -Tamiga Hunk & -Tposix ELF32)
bash pascal/tests/test_pascal_host.sh

# Live QEMU MC68060 verification (split cleanly under 600s each)
python3 -u scripts/test_pascal_qemu.sh --mode cli
python3 -u scripts/test_pascal_qemu.sh --mode gui
```
