#pragma once

#include <array>
#include <string_view>

constexpr double MeterToKm = 1000.0;
constexpr double CentiCreditToCredit = 100.0;
constexpr int SecondsPerDay = 86400;
constexpr int SecondsPerHour = 3600;
constexpr int SecondsPerMinute = 60;

inline constexpr std::array<std::string_view, 1> khaakHiveSubstr = { "hive" };
inline constexpr std::array<std::string_view, 1> khaakNestSubstr = { "nest" };
inline constexpr std::array<std::string_view, 4> khaakInstallationSubstr = {
    "installation", "raid", "station_khk", "landmarks_kha"
};
