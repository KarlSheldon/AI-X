# Ai XBench 64 v0.7 — 13-Theme Engine Guide

> **Branding & Compatibility:** Displayed as **Ai XBench 64 v0.7** (desktop), **Ai X Rom v.07** (ROM/kernel), and **Ai X Shell** (CLI/Shell). Compatible with Workbench 3.1/3.2, Kickstart 3.1/3.2, and AmigaDOS; all system components and queried version numbers report as Workbench/Kickstart 3.1/3.2 for compatibility.

Ai XBench 64 v0.7 includes a live, zero-reboot **13-theme window chrome, menu, palette, and desktop pattern engine** (`m68k_kernel/gui/theme_engine.c`), persisted in `ENV:Sys/theme.prefs` and `ENVARC:Sys/theme.prefs` as an IFF `FORM PREF` chunk (`THME`). Cold boot defaults to **`[2] wb31` (Workbench 3.1/3.2)**.

## Available Themes (13 Presets)

| ID | Slug | Display Name | Chrome Style & Palette |
|---:|------|--------------|------------------------|
| 0 | `wb13` | Workbench 1.3 | Classic Amiga blue background, white/orange accents, sharp square gadgets |
| 1 | `wb20` | Workbench 2.0 | Classic 4-color grey 3D bevel with recessed borders |
| 2 | `wb31` | Workbench 3.1/3.2 | Refined OS 3.2 default with subtle slate-blue active titlebar |
| 3 | `wb4` | Workbench 4 | Glossy sapphire/silver OS 4 bevels & deep blue desktop |
| 4 | `mac7` | Mac OS 7 | System 7 monochrome horizontal pinstripe titlebars |
| 5 | `aqua` | Mac OS X Aqua | Brushed gel silver chrome + red/yellow/green traffic-light buttons |
| 6 | `macos` | Mac OS Current | Light frosted flat chrome with minimal hairlines |
| 7 | `win95` | Windows 95 | Classic teal desktop + raised grey 3D beveled frames |
| 8 | `winxp` | Windows XP | Luna royal-blue rounded gradient titlebars + warm beige panels |
| 9 | `win11` | Windows 11 | Fluent light Mica hairlines + crisp blue backdrop |
| 10 | `beos` | BeOS | Iconic yellow left-aligned tab titlebars |
| 11 | `next` | NeXT PC | Solid black titlebars + charcoal desktop |
| 12 | `gem` | GEM | Atari/PC GEM double-bordered black window frames |

## Switching Themes via GUI (`SYS:Prefs/Themes`)

1. Open `SYS:Prefs/Themes` (from the `Prefs` drawer or type `THEMES` in `Ai X Shell`).
2. Select any of the 13 presets from the scrollable list — the embedded **live preview box** updates immediately showing window chrome, titlebar, buttons (`OK` / `Cancel`), and text field styling.
3. Choose:
   - **Save** — applies live and writes `ENV:Sys/theme.prefs` + `ENVARC:Sys/theme.prefs` (persists across reboots).
   - **Use** — applies live and writes `ENV:Sys/theme.prefs` only (reverts on reboot).
   - **Cancel** — restores the previous active theme and closes the window.

## Switching Themes via Shell CLI (`THEME`)

```text
THEME LIST                 List all 13 presets (* marks active theme)
THEME SHOW                 Display current theme ID, slug, and name
THEME SET <name|slug|id>   Switch theme immediately (session only)
THEME SET win95 SAVE       Switch theme and persist to ENVARC:Sys/theme.prefs
```

## ARexx & Compatibility Notes

- The `WORKBENCH` ARexx port supports live theme changes (e.g., `RX REXX:theme_switch.rexx OS32|MAGICWB|RETRO13|DARK`).
- Changing themes updates active windows, ReAction gadgets, menus, `toolbar.library` icon strips, and `Ai X Shell` chrome instantaneously with **zero reboot**.
- Queried system versions (`Kickstart 40.68` / `Workbench 40.42`) never change across themes.
