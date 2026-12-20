# Building AmigaOS68k in Visual Studio 2022 / 2026 on Windows 11

## Prerequisites
1. **Visual Studio 2022 (17.8+) or Visual Studio 2026** with workloads:
   - *Desktop development with C++*
   - *C++ CMake tools for Windows*
   - *C++ Clang Compiler for Windows* (for native Windows UEFI `BOOTX64.EFI` and `ukernel.elf` builds)
2. **WSL2 (Ubuntu 24.04)** for building the 68060 OS components (`m68k_kernel`, `kickstart`, `amigados`, `arexx`, `tools`, `filesystems`) and assembling the GPT UEFI USB image:
   ```bash
   sudo apt-get update && sudo apt-get install -y \
     cmake ninja-build clang lld nasm gcc-m68k-linux-gnu binutils-m68k-linux-gnu \
     qemu-system-x86 qemu-utils ovmf mtools dosfstools gdisk parted e2fsprogs ntfs-3g exfatprogs zip python3 python3-pil
   ```

## Option A: Open Folder with CMakePresets (Recommended)
1. Download and extract `AmigaDev-src-amigados-checkin.tar.gz` from Google Drive `AmigaDev/src/`.
2. In Visual Studio: **File -> Open -> Folder...** and select `AmigaDev`.
3. Choose a configure preset:
   - `vs2022-msvc-host` — builds host tools & unit tests (`cpu_m68060`, `filesystems`, `partition`) with MSVC.
   - `vs2022-clang-uefi` — builds `BOOTX64.EFI` and `ukernel.elf` natively on Windows with Clang/LLD.
   - `vs2022-wsl-full` — builds the full OS, `AmigaOS68k-AmigaDOS-USB.img`, and the VirtualBox `vbox_vm` outputs (`AmigaOS68k-Workbench32.ova`, `AmigaOS68k-Workbench32-VBoxVM.zip`, `AmigaOS68k-Workbench32.vdi`) inside WSL2.
4. Build via **Build -> Build All** and run tests via **Test -> Run All Tests**.

## Option B: Generate a Native `.sln` Solution
Run from PowerShell:
```powershell
.\scripts\generate_vs_solution.ps1 -WithClangUefi -BuildNow
```
Then open `build\vs2022-msvc-host\AmigaOS68k.sln` in Visual Studio.

## Running in VirtualBox
The `vbox_vm` CMake target (included in `ALL` when `qemu-img` is installed) automatically produces ready-to-import VirtualBox 6.x/7.x packages under `build/linux-full/`. See [VIRTUALBOX_VM.md](VIRTUALBOX_VM.md) for import, USB Tablet seamless mouse, Intel HDA audio, and `HDInstall` instructions.
