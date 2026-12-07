# Specification: Converting X4 Save Game Analyzer (Go -> C++20)

This document provides a comprehensive, step-by-step specification for converting the **X4 Save Game Analyzer** from Go into modern C++ (C++20). It is designed to enable a small coding model (e.g., `qwen2.5-coder`) or a developer to perform a complete, feature-accurate translation of all algorithms, CLI arguments, streaming XML parsing, macro building, extraction, and platform dialogs.

---

## 1. System & Architecture Overview

### 1.1 Objective
Port the high-performance ETL save game parser, interactive CLI, XRCatTool extractor wrapper, and macro map generator from Go 1.21+ to C++20.

### 1.2 Target Stack & Dependencies
* **Language Standard:** C++20 (`std::filesystem`, `std::format` / `fmt`, `std::string_view`, `<concepts>`).
* **Compilers:** MSVC 2022+ (Windows), GCC 12+, Clang 15+.
* **Decompression Library:** `zlib` (`gzopen`, `gzread`, `gzclose`) for `.xml.gz` decompression.
* **JSON Library:** `nlohmann/json` (header-only) for reading and writing `macro_map.json`.
* **Platform APIs:** Windows COM (`IFileOpenDialog`) for file open and folder browser dialogs on Windows (with CLI fallback for Linux/macOS).
* **Embedded Resources:** C++22 / C++20 resource embedding (`#embed` or array generated via `xxd -i` / CMake embedded byte array) for default `macro_map.json`.

---

## 2. Core Data Structures

### 2.1 `Vector3` (`types.hpp`)
```cpp
#pragma once
#include <nlohmann/json.hpp>

struct Vector3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    NLOHMANN_DEFINE_TYPE_INTRUSIVE(Vector3, x, y, z)
};
```

### 2.2 `ComponentInfo` (`types.hpp`)
Intermediate node data stored during streaming XML analysis.
```cpp
#include <string>

struct ComponentInfo {
    std::string parent;
    std::string class_name;
    std::string macro;
    std::string code;
    Vector3 pos;
    bool has_pos = false;
};
```

### 2.3 `ScanResult` (`types.hpp`)
```cpp
struct ScanResult {
    std::string id;
    std::string type;         // Used for Kha'ak ("Hive", "Nest", "Installation")
    std::string name;
    std::string class_name;
    std::string macro;
    std::string owner;
    std::string code;
    bool is_wreck = false;
    bool is_decrypted = false; // Used for Data Vaults
    std::string sector;
    std::string system;
    Vector3 pos;
};
```

### 2.4 `AnalysisResults` (`types.hpp`)
```cpp
#include <unordered_map>
#include <vector>

struct AnalysisResults {
    std::unordered_map<std::string, std::string> info;
    std::vector<ScanResult> khaak;
    std::vector<ScanResult> ships;
    std::vector<ScanResult> unowned;
    std::vector<ScanResult> vaults;
};
```

---

## 3. Formatting & Utility Algorithms

### 3.1 Constants (`constants.hpp`)
```cpp
#pragma once
#include <vector>
#include <string>

constexpr double MeterToKm = 1000.0;
constexpr double CentiCreditToCredit = 100.0;
constexpr int SecondsPerDay = 86400;
constexpr int SecondsPerHour = 3600;
constexpr int SecondsPerMinute = 60;

inline const std::vector<std::string> khaakHiveSubstr = {"hive"};
inline const std::vector<std::string> khaakNestSubstr = {"nest"};
inline const std::vector<std::string> khaakInstallationSubstr = {
    "installation", "raid", "station_khk", "landmarks_kha"
};
```

### 3.2 Utility Functions (`utils.hpp` / `utils.cpp`)
```cpp
#include <string>
#include <iomanip>
#include <sstream>
#include <cmath>

inline std::string formatCredits(const std::string& centiCredits) {
    if (centiCredits.empty()) return "N/A";
    try {
        double val = std::stod(centiCredits);
        double credits = val / CentiCreditToCredit;
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << credits << " Cr";
        return ss.str();
    } catch (...) {
        return "N/A";
    }
}

inline std::string formatGameTime(const std::string& secondsStr) {
    if (secondsStr.empty()) return "N/A";
    try {
        double secVal = std::stod(secondsStr);
        long long totalSec = static_cast<long long>(secVal);
        
        int days = totalSec / SecondsPerDay;
        int rem = totalSec % SecondsPerDay;
        int hours = rem / SecondsPerHour;
        rem %= SecondsPerHour;
        int minutes = rem / SecondsPerMinute;
        int secs = rem % SecondsPerMinute;

        std::string res;
        if (days > 0) res += std::to_string(days) + "d ";
        if (hours > 0) res += std::to_string(hours) + "h ";
        if (minutes > 0) res += std::to_string(minutes) + "m ";
        res += std::to_string(secs) + "s";
        return res;
    } catch (...) {
        return "N/A";
    }
}

inline std::string formatCoord(double v) {
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(1) << (v / MeterToKm) << "km";
    return ss.str();
}
```

---

## 4. High-Performance Streaming XML Parser

### 4.1 Class Filtering Helpers (`parser.cpp`)
```cpp
inline bool isShipClass(std::string_view c) {
    return c == "ship" || c == "ship_s" || c == "ship_m" || c == "ship_l" || c == "ship_xl";
}

inline bool isStationClass(std::string_view c) {
    return c == "station" || c == "weaponplatform";
}

inline bool isVaultClass(std::string_view c) {
    return c == "datavault";
}

inline bool isModuleClass(std::string_view c) {
    return c == "module" || c == "production" || c == "storage" || c == "dockarea" || c == "defence";
}
```

### 4.2 Streaming Tag Parsing & Fast Attribute Extractor
Instead of DOM parsing (which loads 1GB+ XML files entirely into RAM), the parser uses stream reading with delimiter slices (read until `>`).

#### Attribute Parsing Algorithm (`parseAttrs`):
```cpp
#include <string_view>
#include <functional>

void parseAttrs(std::string_view attrs, std::function<void(std::string_view, std::string_view)> cb) {
    while (!attrs.empty()) {
        auto eqIdx = attrs.find('=');
        if (eqIdx == std::string_view::npos) break;

        std::string_view keyPart = attrs.substr(0, eqIdx);
        // Trim leading spaces from key
        auto spaceIdx = keyPart.find_last_of(" \t\r\n");
        if (spaceIdx != std::string_view::npos) {
            keyPart = keyPart.substr(spaceIdx + 1);
        }

        attrs.remove_prefix(eqIdx + 1);

        // Find quote
        auto quoteIdx = attrs.find_first_of("\"'");
        if (quoteIdx == std::string_view::npos) break;

        char quote = attrs[quoteIdx];
        attrs.remove_prefix(quoteIdx + 1);

        auto endQuoteIdx = attrs.find(quote);
        if (endQuoteIdx == std::string_view::npos) break;

        std::string_view val = attrs.substr(0, endQuoteIdx);
        cb(keyPart, val);

        attrs.remove_prefix(endQuoteIdx + 1);
    }
}
```

### 4.3 Streaming Scanner State Machine (`X4SaveScanner::ScanStream`)
Key requirements:
1. **Tag Stacks**:
   - `parentStack`: `std::vector<std::string>` tracks active component IDs.
   - `isCompStack`: `std::vector<bool>` tracks if element is `<component>` (`true`) or `<connection>` (`false`).
2. **Offset Leakage Prevention**:
   - `pendingPos`: `Vector3` object. When inside `<connection>`, `<position>` offsets accumulate into `pendingPos`. When a child `<component>` is encountered, `pendingPos` is transferred to `info.pos` and reset to `{0,0,0}`.
   - **CRITICAL FIX:** When `</connection>` is closed, `pendingPos` **MUST BE CLEARED** (`pendingPos = {}`). This prevents empty connection offsets from leaking into sibling components!

#### Core Hierarchy Resolver (`resolveHierarchy`):
```cpp
std::tuple<std::string, std::string, Vector3> X4SaveScanner::resolveHierarchy(
    const std::string& targetID,
    const std::unordered_map<std::string, ComponentInfo>& idToInfo) 
{
    std::string sectorCode = "Unknown";
    std::string systemName = "Unknown";
    Vector3 sectorPos{0.0, 0.0, 0.0};
    bool foundSector = false;

    std::string traceID = targetID;
    while (!traceID.empty()) {
        auto it = idToInfo.find(traceID);
        if (it == idToInfo.end()) break;

        const auto& info = it->second;

        if (info.class_name == "sector" && sectorCode == "Unknown") {
            std::string lowerMacro = info.macro;
            std::transform(lowerMacro.begin(), lowerMacro.end(), lowerMacro.begin(), ::tolower);
            
            auto mIt = macroMap.find(lowerMacro);
            if (mIt != macroMap.end()) {
                sectorCode = mIt->second;
            } else if (!info.code.empty()) {
                sectorCode = info.code;
            } else {
                sectorCode = info.macro;
            }
            foundSector = true;
            traceID = info.parent;
            continue; // Do NOT add sector's own position to sector-relative offset sum
        }

        if (!foundSector && info.has_pos) {
            sectorPos.x += info.pos.x;
            sectorPos.y += info.pos.y;
            sectorPos.z += info.pos.z;
        }

        if (info.class_name == "cluster") {
            std::string lowerMacro = info.macro;
            std::transform(lowerMacro.begin(), lowerMacro.end(), lowerMacro.begin(), ::tolower);
            
            auto mIt = macroMap.find(lowerMacro);
            if (mIt != macroMap.end()) {
                systemName = mIt->second;
            } else {
                systemName = info.macro;
            }
        }

        traceID = info.parent;
    }

    return {sectorCode, systemName, sectorPos};
}
```

---

## 5. Macro Map Generator & Text Resolver

### 5.1 Text Resolver (`resolveText` Algorithm)
Translates X4 macro strings containing localization tags (e.g. `{20001, 101}`) into readable names and strips redundant voice/comment parentheses.

```cpp
#include <regex>
#include <string>
#include <unordered_map>
#include <algorithm>

std::string resolveText(
    const std::string& input,
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& allTrans,
    int depth = 0) 
{
    if (depth > 10) return input;

    static const std::regex reTag(R"(\{([\d]+),([\d]+)\})");
    std::string text = input;
    
    // 1. Recursive tag replacement
    std::smatch match;
    while (std::regex_search(text, match, reTag)) {
        std::string page = match[1].str();
        // Trim leading zeros
        page.erase(0, std::min(page.find_first_not_of('0'), page.size() - 1));
        if (page.empty() && !match[1].str().empty()) page = "0";

        std::string id = match[2].str();
        std::string replacement = match.str();

        auto pIt = allTrans.find(page);
        if (pIt != allTrans.end()) {
            auto tIt = pIt->second.find(id);
            if (tIt != pIt->second.end()) {
                replacement = resolveText(tIt->second, allTrans, depth + 1);
            }
        }

        text.replace(match.position(0), match.length(0), replacement);
    }

    // 2. Unescape escaped parentheses and brackets
    auto replaceAll = [](std::string& s, const std::string& from, const std::string& to) {
        size_t pos = 0;
        while ((pos = s.find(from, pos)) != std::string::npos) {
            s.replace(pos, from.length(), to);
            pos += to.length();
        }
    };
    replaceAll(text, R"(\()", "(");
    replaceAll(text, R"(\))", ")");
    replaceAll(text, R"(\{)", "{");
    replaceAll(text, R"(\})", "}");

    // 3. Balanced Parenthesis Cleaning at Start
    if (text.rfind("(", 0) == 0) {
        int count = 0;
        int endIdx = -1;
        for (int i = 0; i < static_cast<int>(text.length()); ++i) {
            if (text[i] == '(') count++;
            else if (text[i] == ')') {
                count--;
                if (count == 0) { endIdx = i; break; }
            }
        }
        if (endIdx != -1 && endIdx < static_cast<int>(text.length()) - 1) {
            std::string inner = text.substr(1, endIdx - 1);
            std::string remaining = text.substr(endIdx + 1);
            // Trim whitespace
            remaining.erase(0, remaining.find_first_not_of(" \t"));
            
            std::string lowerRem = remaining;
            std::string lowerInner = inner;
            std::transform(lowerRem.begin(), lowerRem.end(), lowerRem.begin(), ::tolower);
            std::transform(lowerInner.begin(), lowerInner.end(), lowerInner.begin(), ::tolower);

            if (!remaining.empty() && (lowerRem.find(lowerInner) != std::string::npos || inner.length() > 20)) {
                text = remaining;
            }
        }
    }

    // 4. Balanced Parenthesis Cleaning at End
    if (!text.empty() && text.back() == ')') {
        int startIdx = -1;
        int count = 0;
        for (int i = static_cast<int>(text.length()) - 1; i >= 0; --i) {
            if (text[i] == ')') count++;
            else if (text[i] == '(') {
                count--;
                if (count == 0) { startIdx = i; break; }
            }
        }
        if (startIdx > 0) {
            std::string inner = text.substr(startIdx + 1, text.length() - startIdx - 2);
            std::string preceding = text.substr(0, startIdx);
            preceding.erase(preceding.find_last_not_of(" \t") + 1);

            std::string lowerInner = inner;
            std::transform(lowerInner.begin(), lowerInner.end(), lowerInner.begin(), ::tolower);
            std::string lowerPre = preceding;
            std::transform(lowerPre.begin(), lowerPre.end(), lowerPre.begin(), ::tolower);

            if (!preceding.empty() && (
                lowerPre.find(lowerInner) != std::string::npos ||
                lowerInner.rfind("voice:", 0) == 0 ||
                lowerInner.rfind("comment:", 0) == 0 ||
                lowerInner.rfind("speak as", 0) == 0 ||
                lowerInner.rfind("do not translate", 0) == 0 ||
                inner.length() > 30)) 
            {
                text = preceding;
            }
        }
    }

    // Final whitespace trim
    text.erase(0, text.find_first_not_of(" \t\r\n"));
    text.erase(text.find_last_not_of(" \t\r\n") + 1);
    return text;
}
```

### 5.2 Manual Overrides Table
Must be appended after resolving mappings from `./game-data`:
```cpp
inline const std::unordered_map<std::string, std::string> macroOverrides = {
    {"landmarks_kha_nest_01_macro",             "Kha'ak Nest Installation"},
    {"landmarks_kha_hive_01_macro",             "Kha'ak Hive Installation"},
    {"landmarks_kha_weaponplatform_01_macro", "Kha'ak Weapon Platform"},
    {"ship_par_l_expeditionary_01_euh_macro", "Trinity"}
};
```

---

## 6. Game Data Extractor & External Tool Integration

### 6.1 Cat Tool Invocation (`extractor.cpp`)
Executes `XRCatTool.exe` to unpack `.cat` catalog files into `./game-data`.

Command format:
```bash
./XRCatTool.exe -in <cat1> -in <cat2> ... -out <outputDir> -include xml
```

#### C++ Process Execution on Windows:
```cpp
#ifdef _WIN32
#include <windows.h>

bool runCatTool(const std::string& exe, const std::vector<std::string>& cats, const std::string& outputDir) {
    std::filesystem::create_directories(outputDir);

    std::string cmdLine = "\"" + exe + "\"";
    for (const auto& cat : cats) {
        cmdLine += " -in \"" + cat + "\"";
    }
    cmdLine += " -out \"" + outputDir + "\" -include xml";

    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi = { 0 };

    if (!CreateProcessA(NULL, cmdLine.data(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        return false;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}
#endif
```

---

## 7. Interactive UI & Platform File Dialogs

### 7.1 Windows Native Dialog Implementation (`dialog_windows.cpp`)
Uses Windows COM `IFileOpenDialog` to select save files and `IFileOpenDialog` with `FOS_PICKFOLDERS` to pick the X4 game directory.

```cpp
#ifdef _WIN32
#include <windows.h>
#include <shobjidl.h>
#include <string>
#include <iostream>

std::string openFileDialog() {
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return "";

    IFileOpenDialog* pFileOpen = nullptr;
    hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));
    if (SUCCEEDED(hr)) {
        COMDLG_FILTERSPEC fileTypes[] = {
            { L"X4 Save Files (*.xml.gz; *.xml)", L"*.xml.gz;*.xml" },
            { L"All Files (*.*)", L"*.*" }
        };
        pFileOpen->SetFileTypes(2, fileTypes);
        pFileOpen->SetTitle(L"Select X4 Save Game");

        hr = pFileOpen->Show(NULL);
        if (SUCCEEDED(hr)) {
            IShellItem* pItem = nullptr;
            hr = pFileOpen->GetResult(&pItem);
            if (SUCCEEDED(hr)) {
                PWSTR pszFilePath = nullptr;
                hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
                if (SUCCEEDED(hr)) {
                    std::wstring ws(pszFilePath);
                    std::string path(ws.begin(), ws.end());
                    CoTaskMemFree(pszFilePath);
                    pItem->Release();
                    pFileOpen->Release();
                    CoUninitialize();
                    return path;
                }
                pItem->Release();
            }
        }
        pFileOpen->Release();
    }
    CoUninitialize();
    return "";
}

std::string openFolderDialog() {
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return "";

    IFileOpenDialog* pFolderOpen = nullptr;
    hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFolderOpen));
    if (SUCCEEDED(hr)) {
        DWORD dwOptions;
        if (SUCCEEDED(pFolderOpen->GetOptions(&dwOptions))) {
            pFolderOpen->SetOptions(dwOptions | FOS_PICKFOLDERS);
        }
        pFolderOpen->SetTitle(L"Select X4 Foundations Root Directory");

        hr = pFolderOpen->Show(NULL);
        if (SUCCEEDED(hr)) {
            IShellItem* pItem = nullptr;
            hr = pFolderOpen->GetResult(&pItem);
            if (SUCCEEDED(hr)) {
                PWSTR pszFolderPath = nullptr;
                hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFolderPath);
                if (SUCCEEDED(hr)) {
                    std::wstring ws(pszFolderPath);
                    std::string path(ws.begin(), ws.end());
                    CoTaskMemFree(pszFolderPath);
                    pItem->Release();
                    pFolderOpen->Release();
                    CoUninitialize();
                    return path;
                }
                pItem->Release();
            }
        }
        pFolderOpen->Release();
    }
    CoUninitialize();
    return "";
}
#endif
```

---

## 8. Command-Line Arguments & Interactive Flow

### 8.1 CLI Flags Specification
The program must support identical flag names as the Go executable:

| Flag Name | Type | Description | Default |
|---|---|---|---|
| `-path` / `--path` | `string` | Path to save game file (`.xml` or `.xml.gz`) | `""` |
| `-ship` / `--ship` | `string` | Search query for ship name, macro, or code | `""` |
| `-khaak` / `--khaak` | `bool` | Scan for Kha'ak targets | `false` |
| `-unowned` / `--unowned` | `bool` | Search for unowned / abandoned ships | `false` |
| `-vaults` / `--vaults` | `bool` | List all Data Vaults and status | `false` |
| `-build-map` / `--build-map` | `bool` | Rebuild `macro_map.json` from `./game-data` | `false` |
| `-extract` / `--extract` | `bool` | Extract XML game data using `XRCatTool.exe` | `false` |
| `-game` / `--game` | `string` | Path to X4 Foundations root directory | `""` |

### 8.2 Interactive Mode Logic (`main.cpp`)
1. If `-extract` is present: run extractor and exit.
2. If `-build-map` is present: run macro builder and exit.
3. If `-path` is omitted: set `isInteractive = true` and call `openFileDialog()`.
4. If no scan criteria (`-khaak`, `-unowned`, `-vaults`, `-ship`) are set: set `isInteractive = true` and present the CLI selection menu:
   ```text
   --- X4 Save Game Analyzer (Interactive Mode) ---
   Select search criteria (comma-separated numbers):
   1. Kha'ak Intelligence Report (Hives & Nests)
   2. Unowned (Abandoned) Ships
   3. Data Vaults (Decrypted status and locations)
   4. Search for ship by name or ID
   5. All of the above
   Choice [1-5]: 
   ```
5. Perform initial streaming scan.
6. Display base save file info (`Player`, `Money`, `Game Time`, `Save Date`).
7. Display section results (Kha'ak, Abandoned Ships, Data Vaults, Ship Search).
8. **Persistent Interactive Search Loop:**
   If `isInteractive` is `true`, enter a persistent `while(true)` loop:
   ```text
   Enter ship name or ID to search for (blank to exit): 
   ```
   Filter and output matching ships instantly against in-memory `results.ships` without re-scanning the save file.

---

## 9. Project Directory & Build System Setup

### 9.1 File Map
```text
x4-save-game-analyzer-cpp/
├── CMakeLists.txt
├── src/
│   ├── main.cpp
│   ├── analyzer/
│   │   ├── types.hpp
│   │   ├── constants.hpp
│   │   ├── utils.hpp
│   │   ├── utils.cpp
│   │   ├── progress.hpp
│   │   ├── parser.hpp
│   │   ├── parser.cpp
│   │   ├── build_map.hpp
│   │   ├── build_map.cpp
│   │   ├── extractor.hpp
│   │   ├── extractor.cpp
│   │   ├── dialog_windows.cpp
│   │   └── default_macro_map.hpp
└── tests/
    ├── parser_test.cpp
    ├── build_map_test.cpp
    └── utils_test.cpp
```

### 9.2 `CMakeLists.txt` Specification
```cmake
cmake_minimum_required(VERSION 3.20)
project(x4-analyzer-cpp CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ZLIB REQUIRED)
find_package(nlohmann_json REQUIRED)

add_executable(x4-analyzer
    src/main.cpp
    src/analyzer/utils.cpp
    src/analyzer/parser.cpp
    src/analyzer/build_map.cpp
    src/analyzer/extractor.cpp
    src/analyzer/dialog_windows.cpp
)

target_link_libraries(x4-analyzer PRIVATE ZLIB::ZLIB nlohmann_json::nlohmann_json)

if(WIN32)
    target_link_libraries(x4-analyzer PRIVATE Ole32 Shell32 User32)
endif()
```

---

## 10. Verification & Test Suite Conversion

The test suite must mirror `parser_test.go`, `build_map_test.go`, and `utils_test.go`:

1. **`TestBasicScan`**: Feeds a mock XML string with `<game>`, `<player>`, `<save>`, `<cluster>`, `<sector>`, and `<ship_l>` to verify player info parsing, sector-relative position accumulation (`(100, 200, 300)`), and macro name resolution.
2. **`TestExtendedScan`**: Verifies filtering of Kha'ak Hives, ownerless ships (`owner="ownerless"`), and decrypted Data Vaults (`read="1"`).
3. **`TestConnectionOffsets`**: Verifies that connection offsets and component offsets sum correctly (`5000 + 100 = 5100`).
4. **`TestConnectionOffsetLeak`**: Verifies that empty `<connection>` offsets are cleared on `</connection>` and do not leak into sibling connections.
5. **`TestFormatCredits` / `TestFormatGameTime` / `TestFormatCoord`**: Validates string formatting edge cases.
