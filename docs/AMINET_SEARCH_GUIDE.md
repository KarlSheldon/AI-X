# AminetSearch 1.0 — GUI Package Browser & IDE Exporter

`AminetSearch` (`/usr/bin/aminetsearch`, `SYS:Tools/AminetSearch`) uses the Ai XBench `toolbar.library` icon strip and window-attached menu library (`amiga_wb_win_chrome`).

## Features

- **Section Filtering:** Quick strip & menu filters across standard Aminet trees (`All`, `biz`, `comm`, `demo`, `dev`, `disk`, `docs`, `driver`, `game`, `gfx`, `hard`, `misc`, `mods`, `mus`, `pix`, `text`, `util`).
- **Search Modes:** Toggle **Name Only** or **All Fields** (name, directory, short description, uploader, author, and readme text). Supports live HTTPS lookup against `https://aminet.net/` (using `ca-fast.crt`) plus an instant built-in curated catalog.
- **Readme Viewer:** Displays `Short:`, `Uploader:`, `Author:`, `Type:`, and package notes; click **Readme** to fetch the live `.readme` file.
- **Download & Unpack:** Downloads archives into the user's Downloads folder (`SYS:Downloads/Aminet/<pkg>`) and unpacks `.lha`/`.zip`/`.tar.gz`.
- **Export to IDE & Compile (ARexx):** Sends `IMPORT "<unpacked_dir>" "<out_dir>"` and `COMPILE` directly to ARexx port `AIXDEV` (falling back to `/usr/bin/amigaconv` when `AiXDev` is not running).

## ARexx Port (`AMINETSEARCH`)

- `SEARCH <query>` — filter by query string
- `SECTION <sec>` — switch section filter
- `SELECT <index>` — highlight package row
- `README` — fetch live `.readme`
- `EXPORT_IDE` — download, unpack, export to `AIXDEV`, and trigger compile
- `QUIT` — close window cleanly

## CLI Options

```
AminetSearch --query hello --section dev --mode all --export-demo --hold-ms 2500
```
