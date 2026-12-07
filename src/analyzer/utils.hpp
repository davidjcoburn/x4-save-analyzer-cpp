#pragma once

#include <string>
#include <string_view>

constexpr char asciiLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

inline bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (asciiLower(a[i]) != asciiLower(b[i])) return false;
    }
    return true;
}

inline bool icontains(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (haystack.size() < needle.size()) return false;
    const char first = asciiLower(needle[0]);
    const size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        if (asciiLower(haystack[i]) == first) {
            bool match = true;
            for (size_t j = 1; j < needle.size(); ++j) {
                if (asciiLower(haystack[i + j]) != asciiLower(needle[j])) {
                    match = false;
                    break;
                }
            }
            if (match) return true;
        }
    }
    return false;
}

inline std::string toLowerCopy(std::string_view sv) {
    std::string out(sv.size(), '\0');
    for (size_t i = 0; i < sv.size(); ++i) {
        out[i] = asciiLower(sv[i]);
    }
    return out;
}

std::string unescapeXmlEntities(std::string_view sv);
std::string_view trimWhitespace(std::string_view sv) noexcept;
std::string formatCredits(std::string_view centiCredits);
std::string formatGameTime(std::string_view secondsStr);
std::string formatSaveDate(std::string_view dateStr);
std::string formatCoord(double v);
