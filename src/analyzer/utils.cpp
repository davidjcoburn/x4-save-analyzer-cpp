#include "utils.hpp"
#include "constants.hpp"
#include <charconv>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <limits>
#include <sstream>

std::string_view trimWhitespace(std::string_view sv) noexcept {
    auto first = sv.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    auto last = sv.find_last_not_of(" \t\r\n");
    return sv.substr(first, last - first + 1);
}

std::string unescapeXmlEntities(std::string_view sv) {
    if (sv.find('&') == std::string_view::npos) {
        return std::string(sv);
    }
    std::string out;
    out.reserve(sv.size());
    for (size_t i = 0; i < sv.size(); ++i) {
        if (sv[i] == '&') {
            std::string_view rem = sv.substr(i);
            if (rem.starts_with("&apos;")) { out.push_back('\''); i += 5; continue; }
            if (rem.starts_with("&quot;")) { out.push_back('"');  i += 5; continue; }
            if (rem.starts_with("&amp;"))  { out.push_back('&');  i += 4; continue; }
            if (rem.starts_with("&lt;"))   { out.push_back('<');  i += 3; continue; }
            if (rem.starts_with("&gt;"))   { out.push_back('>');  i += 3; continue; }
        }
        out.push_back(sv[i]);
    }
    return out;
}

std::string formatCredits(std::string_view centiCredits) {
    centiCredits = trimWhitespace(centiCredits);
    if (centiCredits.empty()) return "N/A";

    // Exact integer path for centicredits (avoids IEEE-754 precision loss for large balances)
    int64_t raw = 0;
    auto [ptr, ec] = std::from_chars(centiCredits.data(), centiCredits.data() + centiCredits.size(), raw);
    if (ec == std::errc{} && ptr == centiCredits.data() + centiCredits.size()) {
        bool neg = raw < 0;
        uint64_t absVal = neg ? (static_cast<uint64_t>(-(raw + 1)) + 1ULL) : static_cast<uint64_t>(raw);
        uint64_t whole = absVal / 100ULL;
        uint64_t frac = absVal % 100ULL;

        std::ostringstream ss;
        if (neg) ss << '-';
        ss << whole << '.' << std::setw(2) << std::setfill('0') << frac << " Cr";
        return ss.str();
    }

    // Fallback for fractional/scientific strings
    double val = 0.0;
    auto [fptr, fec] = std::from_chars(centiCredits.data(), centiCredits.data() + centiCredits.size(), val);
    if (fec != std::errc{} || fptr != centiCredits.data() + centiCredits.size() || !std::isfinite(val)) {
        return "N/A";
    }
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(2) << (val / CentiCreditToCredit) << " Cr";
    return ss.str();
}

std::string formatGameTime(std::string_view secondsStr) {
    secondsStr = trimWhitespace(secondsStr);
    if (secondsStr.empty()) return "N/A";

    double secVal = 0.0;
    auto [ptr, ec] = std::from_chars(secondsStr.data(), secondsStr.data() + secondsStr.size(), secVal);
    if (ec != std::errc{} || ptr != secondsStr.data() + secondsStr.size() || !std::isfinite(secVal) || secVal < 0.0) {
        return "N/A";
    }
    // Guard against UB when casting large finite doubles to long long (2^63 = 9223372036854775808.0)
    if (secVal >= 9223372036854775808.0) {
        return "N/A";
    }

    long long totalSec = static_cast<long long>(secVal);
    long long days = totalSec / SecondsPerDay;
    int rem = static_cast<int>(totalSec % SecondsPerDay);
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
}

std::string formatSaveDate(std::string_view dateStr) {
    dateStr = trimWhitespace(dateStr);
    if (dateStr.empty()) return "N/A";

    int64_t epoch = 0;
    auto [ptr, ec] = std::from_chars(dateStr.data(), dateStr.data() + dateStr.size(), epoch);
    if (ec == std::errc{} && ptr == dateStr.data() + dateStr.size() && epoch > 0) {
        std::time_t t = static_cast<std::time_t>(epoch);
        std::tm tmBuf{};
#ifdef _WIN32
        if (localtime_s(&tmBuf, &t) == 0) {
#else
        if (localtime_r(&t, &tmBuf) != nullptr) {
#endif
            std::ostringstream ss;
            ss << std::put_time(&tmBuf, "%Y-%m-%d %H:%M:%S");
            return ss.str();
        }
    }
    return std::string(dateStr);
}

std::string formatCoord(double v) {
    double km = v / MeterToKm;
    if (std::abs(km) < 0.05) km = 0.0;
    std::ostringstream ss;
    ss << std::fixed << std::setprecision(1) << km << "km";
    return ss.str();
}
