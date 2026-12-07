#pragma once

#include "types.hpp"
#include <concepts>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>

constexpr bool isShipClass(std::string_view c) noexcept {
    return c == "ship" || c == "ship_s" || c == "ship_m" || c == "ship_l" || c == "ship_xl";
}

constexpr bool isStationClass(std::string_view c) noexcept {
    return c == "station" || c == "weaponplatform";
}

constexpr bool isVaultClass(std::string_view c) noexcept {
    return c == "datavault";
}

constexpr bool isModuleClass(std::string_view c) noexcept {
    return c == "module" || c == "production" || c == "storage" || c == "dockarea" || c == "defence" || c == "buildprocessor";
}

template <typename Callback>
inline void parseAttrs(std::string_view attrs, Callback&& cb) {
    while (!attrs.empty()) {
        auto eqIdx = attrs.find('=');
        if (eqIdx == std::string_view::npos) break;

        std::string_view keyPart = attrs.substr(0, eqIdx);
        auto spaceIdx = keyPart.find_last_of(" \t\r\n");
        if (spaceIdx != std::string_view::npos) {
            keyPart = keyPart.substr(spaceIdx + 1);
        }

        attrs.remove_prefix(eqIdx + 1);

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

struct TransparentStringHash {
    using is_transparent = void;
    size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
    size_t operator()(const std::string& s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
};

class X4SaveScanner {
public:
    using MacroDict  = std::unordered_map<std::string, std::string, TransparentStringHash, std::equal_to<>>;
    using OffsetDict = std::unordered_map<std::string, Vector3, TransparentStringHash, std::equal_to<>>;

    explicit X4SaveScanner(
        const std::unordered_map<std::string, std::string>& macroMap = {},
        const std::unordered_map<std::string, Vector3>& defaultOffsets = {});

    template <typename T>
        requires std::same_as<std::remove_cvref_t<T>, MacroDatabase>
    explicit X4SaveScanner(T&& db)
        : X4SaveScanner(db.names, db.defaultOffsets) {}

    AnalysisResults ScanStream(
        const std::filesystem::path& filePath,
        bool scanKhaak,
        bool scanUnowned,
        bool scanVaults,
        std::string_view shipSearchQuery,
        bool collectAllShips = false,
        bool showProgress = true) const;

    AnalysisResults ScanStreamFromBuffer(
        std::string_view xmlContent,
        bool scanKhaak,
        bool scanUnowned,
        bool scanVaults,
        std::string_view shipSearchQuery,
        bool collectAllShips = false,
        size_t testChunkSize = 0) const;

    bool matchesShipQuery(const ScanResult& item, std::string_view query) const noexcept;
    std::string_view lookupMacro(std::string_view rawMacro, bool allowUnderscoreFallback) const;
    bool lookupDefaultOffset(std::string_view rawMacro, Vector3& outPos) const;

private:
    MacroDict macroMap_;
    MacroDict macroMapNoUnderscore_;
    OffsetDict defaultOffsets_;
};
