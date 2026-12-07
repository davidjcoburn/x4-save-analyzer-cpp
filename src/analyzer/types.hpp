#pragma once

#include <string>
#include <vector>
#include <unordered_map>

struct Vector3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct ScanResult {
    std::string id;
    std::string type;
    std::string name;
    std::string class_name;
    std::string macro;
    std::string owner;
    std::string code;
    bool is_wreck = false;
    bool is_decrypted = false;
    std::string sector;
    std::string system;
    Vector3 pos;
};

struct AnalysisResults {
    bool success = true;
    std::string error;
    std::unordered_map<std::string, std::string> info;
    std::vector<ScanResult> khaak;
    std::vector<ScanResult> ships;
    std::vector<ScanResult> unowned;
    std::vector<ScanResult> vaults;
};

struct MacroDatabase {
    std::unordered_map<std::string, std::string> names;
    std::unordered_map<std::string, Vector3> defaultOffsets;
};
