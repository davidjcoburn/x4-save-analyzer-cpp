# X4 Save Game Analyzer (C++20)

A fast, low-memory C++20 command-line and interactive analyzer for **X4: Foundations** save games (`.xml.gz` and `.xml`).

## Features

- **True Streaming XML Scanner:** Processes multi-gigabyte saves through a 512 KB sliding window with an active hierarchy stack (~1 MB buffer footprint; no DOM or global component hash table).
- **Exact In-Game Sector Coordinates:**
  - Resolves predefined static zone and local highway offsets (`<offset default="1"/>`) extracted from X4 universe map definitions.
  - Uses live out-of-sector physics coordinates (`<movement><position><read>`) for moving ships while ignoring duplicate write buffers, autopilot waypoints, and docking reservations.
- **Supports `.xml.gz` & `.xml` Saves:** Built-in `zlib` streaming decompression with real-time progress bar.
- **Intelligence Reports & Search:**
  - **Kha'ak Intelligence:** Locates active Kha'ak Hives, Nests, and Weapon Platforms (excluding individual station modules and wrecks).
  - **Abandoned Ships:** Finds claimable ownerless ships across the galaxy (excluding wrecks).
  - **Data Vaults:** Lists all Data Vault coordinates and Locked/Decrypted status.
  - **Ship Search:** Instant case-insensitive search by custom ship name, resolved model name (e.g., `Cutlass`, `Asgard`, `Behemoth`), macro, code, or component ID.
- **Parallel Macro & Map Offset Builder:** Multi-threaded `--build-map` indexer resolves X4 English localization strings (`0001-L044.xml` with `0001.xml` mod fallback), strips translator/voice comments, and extracts static zone/highway offsets in ~1 second.

## Building

### Prerequisites
- **CMake** 3.20+
- **C++20 compiler** (MSVC 2022+, GCC 12+, or Clang 15+)
- Dependencies (`nlohmann/json` and `zlib`) are fetched automatically via CMake `FetchContent` if not installed on the system.

### Compile & Run Tests

```powershell
cmake -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The compiled executable will be at `build/Release/x4-analyzer.exe` (Windows MSVC) or `build/x4-analyzer` (Linux/macOS).

## Usage

### Command Line

```powershell
./build/Release/x4-analyzer.exe --path "path/to/save_001.xml.gz" --khaak --unowned --vaults --ship "Cutlass"
```

### CLI Options

| Flag | Description |
|---|---|
| `-path`, `--path <file>` | Path to X4 save game file (`.xml` or `.xml.gz`) |
| `-ship`, `--ship <query>` | Search ships by custom name, model name, macro, code, or ID |
| `-khaak`, `--khaak` | Scan for Kha'ak Hives, Nests, and Installations |
| `-unowned`, `--unowned` | Scan for claimable unowned / abandoned ships |
| `-vaults`, `--vaults` | List all Data Vaults and Locked/Decrypted status |
| `-extract`, `--extract` | Extract XML game data (base game + `extensions/`) via `XRCatTool.exe` |
| `-game`, `--game <dir>` | Path to X4 Foundations root directory (used with `--extract`) |
| `-build-map`, `--build-map` | Rebuild `macro_map.json` (names + static zone offsets) from `./game-data` |
| `-h`, `--help` | Display help message |

Both `--flag value` and `--flag=value` syntax are supported.

### Interactive Mode

Running `x4-analyzer` without `--path` (or without scan flags) launches Interactive Mode:
1. Opens a native Windows file picker dialog to select your `.xml.gz` / `.xml` save file.
2. Presents a numbered menu to select Kha'ak targets, Abandoned Ships, Data Vaults, Ship Search, or All.
3. Enters an interactive ship search loop over in-memory ship records so you can run repeated queries instantly without re-scanning the save file.

## Updating Ship & Map Data (DLCs & Mods)

A prebuilt `macro_map.json` is included. To regenerate it with your own installed DLCs and mods:

1. **Obtain `XRCatTool.exe`:**
   - Install **X Tools** from your Steam Library (under *Tools*) or download the X Catalog Tool from Egosoft, and place `XRCatTool.exe` in the project directory.
2. **Extract XML Game Data:**
   ```powershell
   ./build/Release/x4-analyzer.exe --extract --game "C:\Program Files (x86)\Steam\steamapps\common\X4 Foundations"
   ```
   *(Omit `--game` on Windows to pick the folder interactively. Extracts base catalogs to `./game-data/main` and all DLC/mod catalogs to `./game-data/<extension>`.)*
3. **Rebuild `macro_map.json`:**
   ```powershell
   ./build/Release/x4-analyzer.exe --build-map
   ```

## Project Structure

- `src/main.cpp` — CLI argument parser, interactive menu, and report formatting.
- `src/analyzer/parser.hpp` / `parser.cpp` — Chunked streaming XML scanner and stack-based coordinate resolver.
- `src/analyzer/build_map.hpp` / `build_map.cpp` — Multi-threaded X4 localization resolver and static zone/highway offset builder.
- `src/analyzer/extractor.hpp` / `extractor.cpp` — `XRCatTool` wrapper for base game and extension `.cat` catalogs.
- `src/analyzer/dialog.hpp` / `dialog_windows.cpp` — Native Windows COM file/folder dialogs (`IFileOpenDialog`) with CLI fallback.
- `src/analyzer/utils.hpp` / `utils.cpp` — Credit, duration, timestamp, coordinate, and string utilities.
- `tests/` — Unit and regression test suite (`ctest`).
- `macro_map.json` — Prebuilt macro name dictionary and static sector zone/highway offsets.
