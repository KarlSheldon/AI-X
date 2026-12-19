# Installing and Booting AmigaOS68k (USB & Internal Hard Drive)

## Flashing the UEFI Bootable USB Image
1. Download `AmigaOS68k-AmigaDOS-USB.img` and its `.sha256` from Google Drive `AmigaDev/releases/`.
2. Verify checksum on Windows PowerShell:
   ```powershell
   Get-FileHash AmigaOS68k-AmigaDOS-USB.img -Algorithm SHA256
   ```
3. Write the image to a USB flash drive (>= 512 MB) using **Rufus** (DD Image mode) or **balenaEtcher** or `dd` on Linux:
   ```bash
   sudo dd if=AmigaOS68k-AmigaDOS-USB.img of=/dev/sdX bs=4M status=progress conv=fsync
   ```

## Booting on a Post-2015 Intel or AMD PC
1. Enter UEFI Firmware Settings and disable **Secure Boot** (unsigned clean-room kernel).
2. Select the USB flash drive from the UEFI Boot Menu.
3. The system boots `BOOTX64.EFI` -> `ukernel.elf` -> MC68060 CPU/FPU/MMU -> Kickstart 3.1 -> `S:Startup-Sequence` -> **`1.SYS:>`** AmigaDOS 3.1 Shell.

## Partitioning, Formatting & Installing to an Internal SSD/HDD
At the `1.SYS:>` prompt:
- Inspect disks: `HDPart LIST`
- Interactive partition manager: `HDPart` (supports GPT, MBR, and Amiga RDB)
- Format any volume: `Format DRIVE DH0: NAME System PFS3 QUICK` (also supports `OFS`, `FFS`, `FAT12`, `FAT16`, `FAT32`, `EXFAT`, `EXT2`, `EXT3`, `EXT4`, `NTFS`, `HFS`, `HFSPLUS`)
- Guided or automatic install to an internal NVMe/SATA drive:
  ```
  HDInstall
  ```
  or unattended:
  ```
  HDInstall TARGET nvme0n1 AUTO
  ```
  This creates a GPT layout (64 MB FAT32 UEFI ESP + PFS3 `AmigaSys` `DH0:`), formats both volumes, copies `BOOTX64.EFI`, `ukernel.elf`, Kickstart ROMs, `.kmod` drivers, and `SYS:`, and verifies checksums. Reboot and remove the USB drive to boot directly from the internal disk.
