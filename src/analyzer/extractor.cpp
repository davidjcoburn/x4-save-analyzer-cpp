#include "extractor.hpp"
#include "utils.hpp"
#include <algorithm>
#include <iostream>
#include <string>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {
#ifdef _WIN32
// Quotes a single argument according to Windows CommandLineToArgvW / MSVCRT rules.
std::wstring quoteWindowsArg(std::wstring_view arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
        return std::wstring(arg);
    }
    std::wstring out;
    out.reserve(arg.size() + 4);
    out.push_back(L'"');
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            out.push_back(c);
            backslashes = 0;
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}
#endif
} // namespace

bool runCatTool(const fs::path& exe, const std::vector<fs::path>& cats, const fs::path& outputDir) {
    if (cats.empty()) {
        std::cerr << "No .cat files provided for extraction." << std::endl;
        return false;
    }

    std::error_code ec;
    fs::create_directories(outputDir, ec);
    if (ec) {
        std::cerr << "Failed to create output directory " << outputDir.string() << ": " << ec.message() << std::endl;
        return false;
    }

#ifdef _WIN32
    std::wstring cmdLine = quoteWindowsArg(exe.wstring());
    for (const auto& cat : cats) {
        cmdLine += L" -in " + quoteWindowsArg(cat.wstring());
    }
    cmdLine += L" -out " + quoteWindowsArg(outputDir.wstring()) + L" -include xml";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    if (!CreateProcessW(nullptr, cmdLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        std::cerr << "Failed to start process: " << exe.string() << " (Error " << GetLastError() << ")" << std::endl;
        return false;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return exitCode == 0;
#else
    std::vector<std::string> args;
    args.reserve(cats.size() * 2 + 6);
    args.push_back(exe.string());
    for (const auto& cat : cats) {
        args.push_back("-in");
        args.push_back(cat.string());
    }
    args.push_back("-out");
    args.push_back(outputDir.string());
    args.push_back("-include");
    args.push_back("xml");

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);

    pid_t pid = fork();
    if (pid < 0) {
        std::cerr << "Failed to fork process for: " << exe.string() << std::endl;
        return false;
    }
    if (pid == 0) {
        execvp(argv[0], argv.data());
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        return false;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

bool extractGameData(const fs::path& exePath, const fs::path& gameRoot, const fs::path& outputBase) {
    std::error_code ec;
    if (!fs::exists(exePath, ec)) {
        std::cerr << "XRCatTool not found at: " << exePath.string() << std::endl;
        return false;
    }

    auto collectCatFiles = [](const fs::path& dir) {
        std::vector<fs::path> cats;
        std::error_code dirEc;
        for (const auto& entry : fs::directory_iterator(dir, dirEc)) {
            if (entry.is_regular_file(dirEc) && iequals(entry.path().extension().string(), ".cat")) {
                cats.push_back(entry.path());
            }
        }
        std::sort(cats.begin(), cats.end());
        return cats;
    };

    bool extractedAny = false;

    // 1. Main game .cat files -> <outputBase>/main
    auto mainCats = collectCatFiles(gameRoot);
    if (!mainCats.empty()) {
        std::cout << "Extracting " << mainCats.size() << " main catalog files..." << std::endl;
        if (!runCatTool(exePath, mainCats, outputBase / "main")) {
            std::cerr << "Failed to extract main game catalog files." << std::endl;
            return false;
        }
        extractedAny = true;
    }

    // 2. Extensions & DLCs -> <outputBase>/<extension_name>
    fs::path extDir = gameRoot / "extensions";
    if (fs::exists(extDir, ec) && fs::is_directory(extDir, ec)) {
        std::vector<fs::path> extFolders;
        std::error_code iterEc;
        for (const auto& entry : fs::directory_iterator(extDir, iterEc)) {
            std::error_code entryEc;
            if (entry.is_directory(entryEc) && !entryEc) {
                extFolders.push_back(entry.path());
            }
        }
        std::sort(extFolders.begin(), extFolders.end());

        for (const auto& folder : extFolders) {
            auto extCats = collectCatFiles(folder);
            if (!extCats.empty()) {
                std::cout << "Extracting extension: " << folder.filename().string()
                          << " (" << extCats.size() << " catalogs)..." << std::endl;
                if (!runCatTool(exePath, extCats, outputBase / folder.filename())) {
                    std::cerr << "Failed to extract extension: " << folder.filename().string() << std::endl;
                    return false;
                }
                extractedAny = true;
            }
        }
    }

    if (!extractedAny) {
        std::cerr << "No .cat files found in " << gameRoot.string() << std::endl;
        return false;
    }

    return true;
}
