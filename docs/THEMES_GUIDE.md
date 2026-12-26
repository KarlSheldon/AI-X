# Ai XBench 64 v0.7 — 13-Theme Engine Guide

Ai XBench 64 v0.7 ships a live, zero-reboot **13-theme window chrome, menu, palette, and desktop pattern engine** (`m68k_kernel/gui/theme_engine.c`, persisted in `ENVARC:Sys/theme.prefs` as `FORM PREF` `THME` chunk).

## Available Themes

| ID | Slug | Display Name | Chrome Style |
|---:|------|--------------|--------------|
| 0 | `wb13` | Workbench 1.3 | Classic Amiga blue/white/orange |
| 1 | `wb20` | Workbench 2.0 | Classic 4-color grey 3D bevel |
| 2 | `wb31` | Workbench 3.1/3.2 | Refined OS 3.2 default |
| 3 | `wb4` | Workbench 4 | Glossy sapphire/silver OS 4 |
| 4 | `mac7` | Mac OS 7 | System 7 monochrome pinstripes |
| 5 | `aqua` | Mac OS X Aqua | Brushed gel silver + traffic lights |
| 6 | `macos` | Mac OS Current | Light frosted flat chrome |
| 7 | `win95` | Windows 95 | Classic teal desktop + silver 3D |
| 8 | `winxp` | Windows XP | Luna royal blue + beige |
| 9 | `win11` | Windows 11 | Fluent light Mica hairlines |
| 10 | `beos` | BeOS | Yellow left-tab titlebars |
| 11 | `next` | NeXT PC | Black titlebars + charcoal desktop |
| 12 | `gem` | GEM | Double-bordered black frame |

## Switching Themes

- **GUI:** Open `SYS:Prefs/Themes` to preview any of the 13 presets live and click **Save** (writes `ENV:` + `ENVARC:`), **Use** (writes `ENV:`), or **Cancel** (reverts).
- **Shell CLI:**
  ```
  THEME LIST
  THEME SHOW
  THEME SET aqua
  THEME SET win95 SAVE
  ```
- **Compatibility:** Window/screen/system queried compatibility versions remain Kickstart 40.68 / Workbench 40.42 across all themes.
