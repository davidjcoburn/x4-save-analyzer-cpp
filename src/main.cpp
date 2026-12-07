#include "analyzer/types.hpp"
#include "analyzer/constants.hpp"
#include "analyzer/utils.hpp"
#include "analyzer/parser.hpp"
#include "analyzer/build_map.hpp"
#include "analyzer/extractor.hpp"
#include "analyzer/dialog.hpp"
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

void printHelp() {
    std::cout << "X4 Save Game Analyzer (C++20)\n"
              << "Usage: x4-analyzer [options]\n\n"
              << "Options:\n"
              << "  -path, --path <file>     Path to save game file (.xml or .xml.gz)\n"
              << "  -ship, --ship <query>    Search query for ship name, macro, or code\n"
              << "  -khaak, --khaak          Scan for Kha'ak targets\n"
              << "  -unowned, --unowned      Search for unowned / abandoned ships\n"
              << "  -vaults, --vaults        List all Data Vaults and decrypted status\n"
              << "  -build-map, --build-map  Rebuild macro_map.json from ./game-data\n"
              << "  -extract, --extract      Extract XML game data using XRCatTool.exe\n"
              << "  -game, --game <dir>      Path to X4 Foundations root directory\n"
              << "  -h, --help               Display this help message\n";
}

void printShipItem(const ScanResult& item) {
    const std::string& codeStr = item.code.empty() ? item.id : item.code;
    std::cout << "  - " << item.name << " (" << item.class_name << ") ID: " << codeStr << " | Owner: " << item.owner << "\n"
              << "    Sector: " << item.sector << " | System: " << item.system << "\n"
              << "    Position: X: " << formatCoord(item.pos.x) << ", Y: " << formatCoord(item.pos.y) << ", Z: " << formatCoord(item.pos.z) << "\n";
}

} // namespace

int main(int argc, char* argv[]) {
    fs::path savePath;
    fs::path gameDir;
    std::string shipQuery;
    bool scanKhaak = false;
    bool scanUnowned = false;
    bool scanVaults = false;
    bool buildMapFlag = false;
    bool extractFlag = false;
    bool isInteractive = false;
    bool showInitialShips = false;

    for (int i = 1; i < argc; ++i) {
        std::string_view rawArg = argv[i];
        std::string_view arg = rawArg;
        std::string_view inlineVal;
        bool hasInlineVal = false;
        if (auto eq = rawArg.find('='); eq != std::string_view::npos && !rawArg.empty() && rawArg[0] == '-') {
            arg = rawArg.substr(0, eq);
            inlineVal = rawArg.substr(eq + 1);
            hasInlineVal = true;
        }

        auto nextValue = [&](std::string_view& out) -> bool {
            if (hasInlineVal) {
                out = inlineVal;
                return true;
            }
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << "\n";
                return false;
            }
            out = argv[++i];
            return true;
        };

        if (arg == "-path" || arg == "--path") {
            std::string_view v;
            if (!nextValue(v)) return 1;
            savePath = fs::path(v);
        } else if (arg == "-ship" || arg == "--ship") {
            std::string_view v;
            if (!nextValue(v)) return 1;
            shipQuery = std::string(v);
            showInitialShips = true;
        } else if (arg == "-khaak" || arg == "--khaak") {
            scanKhaak = true;
        } else if (arg == "-unowned" || arg == "--unowned") {
            scanUnowned = true;
        } else if (arg == "-vaults" || arg == "--vaults") {
            scanVaults = true;
        } else if (arg == "-build-map" || arg == "--build-map") {
            buildMapFlag = true;
        } else if (arg == "-extract" || arg == "--extract") {
            extractFlag = true;
        } else if (arg == "-game" || arg == "--game") {
            std::string_view v;
            if (!nextValue(v)) return 1;
            gameDir = fs::path(v);
        } else if (arg == "-h" || arg == "--help") {
            printHelp();
            return 0;
        } else {
            std::cerr << "Unknown option: " << rawArg << "\n\n";
            printHelp();
            return 1;
        }
    }

    if (extractFlag) {
        if (gameDir.empty()) {
            std::cout << "Select X4 Foundations Root Directory..." << std::endl;
            gameDir = openFolderDialog();
        }
        if (gameDir.empty() || !fs::exists(gameDir)) {
            std::cerr << "Invalid X4 Foundations directory." << std::endl;
            return 1;
        }

        fs::path catTool = "XRCatTool.exe";
        if (!fs::exists(catTool) && argc > 0) {
            fs::path sibling = fs::path(argv[0]).parent_path() / "XRCatTool.exe";
            if (fs::exists(sibling)) catTool = sibling;
        }

        if (extractGameData(catTool, gameDir, "./game-data")) {
            std::cout << "Extraction complete!" << std::endl;
            if (!buildMapFlag) return 0;
        } else {
            std::cerr << "Extraction failed." << std::endl;
            return 1;
        }
    }

    if (buildMapFlag) {
        std::cout << "Rebuilding macro_map.json from ./game-data..." << std::endl;
        if (buildMacroMap("./game-data", "macro_map.json")) {
            return 0;
        } else {
            std::cerr << "Failed to build macro map." << std::endl;
            return 1;
        }
    }

    if (savePath.empty()) {
        isInteractive = true;
        std::cout << "No save game path provided. Opening file dialog..." << std::endl;
        savePath = openFileDialog();
        if (savePath.empty()) {
            std::cerr << "No save game file selected. Exiting." << std::endl;
            return 1;
        }
    }

    if (!scanKhaak && !scanUnowned && !scanVaults && !showInitialShips) {
        isInteractive = true;
        std::cout << "\n--- X4 Save Game Analyzer (Interactive Mode) ---\n"
                  << "Select search criteria (comma-separated numbers):\n"
                  << "1. Kha'ak Intelligence Report (Hives & Nests)\n"
                  << "2. Unowned (Abandoned) Ships\n"
                  << "3. Data Vaults (Decrypted status and locations)\n"
                  << "4. Search for ship by name or ID\n"
                  << "5. All of the above\n"
                  << "Choice [1-5]: ";
        std::string choiceLine;
        if (!std::getline(std::cin, choiceLine)) return 0;

        if (choiceLine.find('5') != std::string::npos) {
            scanKhaak = scanUnowned = scanVaults = true;
            showInitialShips = true;
            std::cout << "Enter ship search term (or leave blank for all ships): ";
            std::getline(std::cin, shipQuery);
            shipQuery = std::string(trimWhitespace(shipQuery));
        } else {
            if (choiceLine.find('1') != std::string::npos) scanKhaak = true;
            if (choiceLine.find('2') != std::string::npos) scanUnowned = true;
            if (choiceLine.find('3') != std::string::npos) scanVaults = true;
            if (choiceLine.find('4') != std::string::npos) {
                showInitialShips = true;
                std::cout << "Enter ship name or ID to search for: ";
                std::getline(std::cin, shipQuery);
                shipQuery = std::string(trimWhitespace(shipQuery));
            }
        }
    }

    fs::path macroMapPath = "macro_map.json";
    if (!fs::exists(macroMapPath) && argc > 0) {
        fs::path sibling = fs::path(argv[0]).parent_path() / "macro_map.json";
        if (fs::exists(sibling)) macroMapPath = sibling;
    }

    auto macroDb = loadMacroDatabase(macroMapPath);
    X4SaveScanner scanner(macroDb);

    std::cout << "\nAnalyzing save game: " << savePath.string() << std::endl;
    // In interactive mode (or when showing all ships with blank query), collect all ships so repeated queries are instant
    bool collectAllShips = isInteractive || (showInitialShips && shipQuery.empty());
    AnalysisResults results = scanner.ScanStream(savePath, scanKhaak, scanUnowned, scanVaults, shipQuery, collectAllShips);
    if (!results.success) {
        return 1;
    }

    std::cout << "\n";
    if (auto it = results.info.find("Save Date"); it != results.info.end())
        std::cout << "  Save Date:    " << formatSaveDate(it->second) << "\n";
    if (auto it = results.info.find("Player"); it != results.info.end())
        std::cout << "  Player:       " << it->second << "\n";
    if (auto it = results.info.find("Money"); it != results.info.end())
        std::cout << "  Money:        " << formatCredits(it->second) << "\n";
    if (auto it = results.info.find("Game Time"); it != results.info.end())
        std::cout << "  Game Time:    " << formatGameTime(it->second) << "\n";
    std::cout << "\n";

    if (scanKhaak) {
        std::cout << "Kha'ak Targets (" << results.khaak.size() << " found):\n";
        for (const auto& item : results.khaak) {
            const std::string& codeStr = item.code.empty() ? item.id : item.code;
            std::cout << "  - " << item.name << " (" << item.type << ") ID: " << codeStr << "\n"
                      << "    Sector: " << item.sector << " | System: " << item.system << "\n"
                      << "    Position: X: " << formatCoord(item.pos.x) << ", Y: " << formatCoord(item.pos.y) << ", Z: " << formatCoord(item.pos.z) << "\n";
        }
        std::cout << "\n";
    }

    if (scanUnowned) {
        std::cout << "Abandoned ships (" << results.unowned.size() << " found):\n";
        for (const auto& item : results.unowned) {
            const std::string& codeStr = item.code.empty() ? item.id : item.code;
            std::cout << "  - " << item.name << " (" << item.class_name << ") ID: " << codeStr << "\n"
                      << "    Sector: " << item.sector << " | System: " << item.system << "\n"
                      << "    Position: X: " << formatCoord(item.pos.x) << ", Y: " << formatCoord(item.pos.y) << ", Z: " << formatCoord(item.pos.z) << "\n";
        }
        std::cout << "\n";
    }

    if (scanVaults) {
        std::cout << "Data Vaults (" << results.vaults.size() << " found):\n";
        for (const auto& item : results.vaults) {
            const std::string& codeStr = item.code.empty() ? item.id : item.code;
            std::cout << "  - " << item.name << " (" << (item.is_decrypted ? "Decrypted" : "Locked") << ") ID: " << codeStr << "\n"
                      << "    Sector: " << item.sector << " | System: " << item.system << "\n"
                      << "    Position: X: " << formatCoord(item.pos.x) << ", Y: " << formatCoord(item.pos.y) << ", Z: " << formatCoord(item.pos.z) << "\n";
        }
        std::cout << "\n";
    }

    if (showInitialShips) {
        std::vector<const ScanResult*> matched;
        matched.reserve(results.ships.size());
        for (const auto& item : results.ships) {
            if (!collectAllShips || scanner.matchesShipQuery(item, shipQuery)) {
                matched.push_back(&item);
            }
        }
        std::cout << "Ship Search Results (" << matched.size() << " found):\n";
        for (const auto* item : matched) {
            printShipItem(*item);
        }
        std::cout << "\n";
    }

    if (isInteractive) {
        while (true) {
            std::cout << "Enter ship name or ID to search for (blank to exit): ";
            std::string q;
            if (!std::getline(std::cin, q)) break;
            std::string_view trimmed = trimWhitespace(q);
            if (trimmed.empty()) break;

            std::cout << "Searching for matches...\n";
            size_t matches = 0;
            for (const auto& item : results.ships) {
                if (scanner.matchesShipQuery(item, trimmed)) {
                    printShipItem(item);
                    ++matches;
                }
            }
            std::cout << "Found " << matches << " matching ships.\n\n";
        }
    }

    return 0;
}
