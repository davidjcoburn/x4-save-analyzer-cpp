#pragma once

#include "types.hpp"
#include <filesystem>
#include <string>
#include <unordered_map>

std::string resolveText(
    const std::string& input,
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& allTrans,
    int depth = 0);

bool buildMacroMap(const std::filesystem::path& gameDataDir, const std::filesystem::path& outputFile = "macro_map.json");

std::unordered_map<std::string, std::string> loadMacroMap(const std::filesystem::path& filePath = "macro_map.json");

MacroDatabase loadMacroDatabase(const std::filesystem::path& filePath = "macro_map.json");
