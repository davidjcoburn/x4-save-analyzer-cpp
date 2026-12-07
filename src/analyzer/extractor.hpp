#pragma once

#include <filesystem>
#include <vector>

bool runCatTool(
    const std::filesystem::path& exePath,
    const std::vector<std::filesystem::path>& catFiles,
    const std::filesystem::path& outputDir);

bool extractGameData(
    const std::filesystem::path& exePath,
    const std::filesystem::path& gameRoot,
    const std::filesystem::path& outputBase);
