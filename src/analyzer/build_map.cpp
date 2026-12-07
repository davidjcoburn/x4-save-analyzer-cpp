#include "build_map.hpp"
#include "default_macro_map.hpp"
#include "utils.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <fstream>
#include <iostream>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kOffsetsJsonKey = "__offsets__";

const std::unordered_map<std::string, std::string> macroOverrides = {
    {"landmarks_kha_nest_01_macro",           "Kha'ak Nest Installation"},
    {"landmarks_kha_hive_01_macro",           "Kha'ak Hive Installation"},
    {"landmarks_kha_weaponplatform_01_macro", "Kha'ak Weapon Platform"},
    {"ship_par_l_expeditionary_01_euh_macro", "Trinity"}
};

std::string_view trimSv(std::string_view sv) noexcept {
    auto first = sv.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    auto last = sv.find_last_not_of(" \t\r\n");
    return sv.substr(first, last - first + 1);
}

bool readFileFast(const fs::path& path, std::string& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    auto endPos = f.tellg();
    if (endPos <= 0) {
        out.clear();
        return true;
    }
    out.resize(static_cast<size_t>(endPos));
    f.seekg(0, std::ios::beg);
    f.read(out.data(), endPos);
    out.resize(static_cast<size_t>(f.gcount()));
    return true;
}

std::string stripUnescapedComments(std::string_view s) {
    std::string out;
    out.reserve(s.size());

    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            out.push_back(s[i]);
            out.push_back(s[i + 1]);
            i += 2;
            continue;
        }
        if (s[i] == '(') {
            int depth = 1;
            size_t j = i + 1;
            while (j < s.size() && depth > 0) {
                if (s[j] == '\\' && j + 1 < s.size()) {
                    j += 2;
                    continue;
                }
                if (s[j] == '(') ++depth;
                else if (s[j] == ')') --depth;
                ++j;
            }
            if (depth == 0) {
                i = j;
                continue;
            }
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

std::string unescapeX4Chars(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char next = s[i + 1];
            if (next == '(' || next == ')' || next == '{' || next == '}') {
                out.push_back(next);
                ++i;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string resolveTextInternal(
    std::string_view input,
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& allTrans,
    int depth)
{
    if (depth > 10) return std::string(input);

    std::string text = stripUnescapedComments(input);

    size_t pos = 0;
    while (pos < text.size()) {
        if (text[pos] == '\\' && pos + 1 < text.size()) {
            pos += 2;
            continue;
        }
        if (text[pos] != '{') {
            ++pos;
            continue;
        }

        size_t commaPos = text.find(',', pos + 1);
        if (commaPos == std::string::npos) break;
        size_t closePos = text.find('}', commaPos + 1);
        if (closePos == std::string::npos) break;

        std::string_view pageSv = trimSv(std::string_view(text).substr(pos + 1, commaPos - pos - 1));
        std::string_view idSv   = trimSv(std::string_view(text).substr(commaPos + 1, closePos - commaPos - 1));

        bool validDigits = !pageSv.empty() && !idSv.empty() &&
            std::all_of(pageSv.begin(), pageSv.end(), [](unsigned char c) { return std::isdigit(c) != 0; }) &&
            std::all_of(idSv.begin(), idSv.end(), [](unsigned char c) { return std::isdigit(c) != 0; });

        if (!validDigits) {
            ++pos;
            continue;
        }

        auto nonZero = pageSv.find_first_not_of('0');
        std::string page = (nonZero == std::string_view::npos) ? "0" : std::string(pageSv.substr(nonZero));
        std::string id(idSv);

        auto pIt = allTrans.find(page);
        if (pIt != allTrans.end()) {
            auto tIt = pIt->second.find(id);
            if (tIt != pIt->second.end()) {
                std::string rep = resolveTextInternal(tIt->second, allTrans, depth + 1);
                text.replace(pos, closePos - pos + 1, rep);
                pos += rep.size();
                continue;
            }
        }
        pos = closePos + 1;
    }

    text = stripUnescapedComments(text);

    if (depth == 0) {
        text = unescapeXmlEntities(unescapeX4Chars(text));
        std::string cleaned;
        cleaned.reserve(text.size());
        bool prevSpace = false;
        for (char c : trimSv(text)) {
            bool isSp = (c == ' ' || c == '\t');
            if (isSp) {
                if (!prevSpace) cleaned.push_back(' ');
                prevSpace = true;
            } else {
                cleaned.push_back(c);
                prevSpace = false;
            }
        }
        return cleaned;
    }

    return text;
}

void parseLocalizationXml(
    std::string_view content,
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& allTrans,
    bool overwriteExisting,
    int& totalTransKeys);

std::string_view extractAttrValue(std::string_view tagAttrs, std::string_view attrName) noexcept {
    size_t cur = 0;
    while (cur < tagAttrs.size()) {
        auto eq = tagAttrs.find('=', cur);
        if (eq == std::string_view::npos) break;

        std::string_view left = tagAttrs.substr(cur, eq - cur);
        auto sp = left.find_last_of(" \t\r\n");
        std::string_view key = (sp == std::string_view::npos) ? left : left.substr(sp + 1);

        auto qStart = tagAttrs.find_first_of("\"'", eq + 1);
        if (qStart == std::string_view::npos) break;
        char q = tagAttrs[qStart];
        auto qEnd = tagAttrs.find(q, qStart + 1);
        if (qEnd == std::string_view::npos) break;

        if (key == attrName) {
            return tagAttrs.substr(qStart + 1, qEnd - (qStart + 1));
        }
        cur = qEnd + 1;
    }
    return {};
}

bool isTagBoundaryChar(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '>' || c == '/';
}

// Finds the matching closing `</tagName>` at nesting depth 0, accounting for nested `<tagName ...>` and XML comments.
size_t findMatchingCloseTag(std::string_view sv, size_t startPos, std::string_view tagName) noexcept;

void parseLocalizationXml(
    std::string_view content,
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& allTrans,
    bool overwriteExisting,
    int& totalTransKeys)
{
    size_t pos = 0;
    while (pos < content.size()) {
        size_t nextComment = content.find("<!--", pos);
        size_t pPos = content.find("<page", pos);
        if (pPos == std::string_view::npos) break;

        if (nextComment != std::string_view::npos && nextComment < pPos) {
            size_t commentEnd = content.find("-->", nextComment + 4);
            if (commentEnd == std::string_view::npos) break;
            pos = commentEnd + 3;
            continue;
        }

        if (pPos + 5 < content.size() && !isTagBoundaryChar(content[pPos + 5])) {
            pos = pPos + 5;
            continue;
        }

        size_t pTagClose = content.find('>', pPos + 5);
        if (pTagClose == std::string_view::npos) break;
        if (content[pTagClose - 1] == '/') {
            pos = pTagClose + 1;
            continue;
        }

        size_t pEnd = findMatchingCloseTag(content, pTagClose + 1, "page");
        if (pEnd >= content.size()) break;

        std::string_view pageHeader = content.substr(pPos + 5, pTagClose - (pPos + 5));
        std::string_view pageBody   = content.substr(pTagClose + 1, pEnd - (pTagClose + 1));
        pos = std::min(content.size(), pEnd + 7);

        std::string_view pageIdSv = trimSv(extractAttrValue(pageHeader, "id"));
        if (pageIdSv.empty()) continue;
        auto nonZero = pageIdSv.find_first_not_of('0');
        std::string pageId = (nonZero == std::string_view::npos) ? "0" : std::string(pageIdSv.substr(nonZero));

        auto& pageMap = allTrans[pageId];

        size_t tCur = 0;
        while (tCur < pageBody.size()) {
            size_t tComment = pageBody.find("<!--", tCur);
            size_t tPos = pageBody.find("<t", tCur);
            if (tPos == std::string_view::npos) break;

            if (tComment != std::string_view::npos && tComment < tPos) {
                size_t cEnd = pageBody.find("-->", tComment + 4);
                if (cEnd == std::string_view::npos) break;
                tCur = cEnd + 3;
                continue;
            }

            if (tPos + 2 < pageBody.size() && !isTagBoundaryChar(pageBody[tPos + 2])) {
                tCur = tPos + 2;
                continue;
            }

            size_t tOpenEnd = pageBody.find('>', tPos + 2);
            if (tOpenEnd == std::string_view::npos) break;
            if (pageBody[tOpenEnd - 1] == '/') {
                tCur = tOpenEnd + 1;
                continue;
            }

            size_t tEnd = findMatchingCloseTag(pageBody, tOpenEnd + 1, "t");
            if (tEnd >= pageBody.size()) break;

            std::string_view tHeader = pageBody.substr(tPos + 2, tOpenEnd - (tPos + 2));
            std::string_view tVal    = pageBody.substr(tOpenEnd + 1, tEnd - (tOpenEnd + 1));
            tCur = std::min(pageBody.size(), tEnd + 4);

            std::string_view tIdSv = trimSv(extractAttrValue(tHeader, "id"));
            if (tIdSv.empty()) continue;
            std::string tId(tIdSv);

            if (overwriteExisting) {
                pageMap[tId] = std::string(tVal);
                ++totalTransKeys;
            } else {
                auto [it, inserted] = pageMap.emplace(std::move(tId), std::string(tVal));
                if (inserted) ++totalTransKeys;
            }
        }
    }
}

// Finds the matching closing `</tagName>` at nesting depth 0, accounting for nested `<tagName ...>` elements.
size_t findMatchingCloseTag(std::string_view sv, size_t startPos, std::string_view tagName) noexcept {
    int depth = 1;
    size_t pos = startPos;
    while (pos < sv.size()) {
        size_t lt = sv.find('<', pos);
        if (lt == std::string_view::npos) return sv.size();

        if (lt + 4 <= sv.size() && sv.substr(lt, 4) == "<!--") {
            size_t cEnd = sv.find("-->", lt + 4);
            if (cEnd == std::string_view::npos) return sv.size();
            pos = cEnd + 3;
            continue;
        }

        if (lt + 2 + tagName.size() <= sv.size() &&
            sv[lt + 1] == '/' &&
            sv.substr(lt + 2, tagName.size()) == tagName &&
            (lt + 2 + tagName.size() == sv.size() || isTagBoundaryChar(sv[lt + 2 + tagName.size()])))
        {
            --depth;
            if (depth == 0) return lt;
            pos = lt + 2 + tagName.size();
            continue;
        }

        if (lt + 1 + tagName.size() <= sv.size() &&
            sv.substr(lt + 1, tagName.size()) == tagName &&
            (lt + 1 + tagName.size() == sv.size() || isTagBoundaryChar(sv[lt + 1 + tagName.size()])))
        {
            size_t gt = sv.find('>', lt + 1 + tagName.size());
            if (gt == std::string_view::npos) return sv.size();
            if (sv[gt - 1] != '/') {
                ++depth;
            }
            pos = gt + 1;
            continue;
        }

        pos = lt + 1;
    }
    return sv.size();
}

// Extracts sector-level default zone and highway offsets from `<connection ... ref="zones"|"zonehighways">` blocks.
void extractSectorChildOffsets(
    std::string_view sv,
    std::vector<std::pair<std::string, Vector3>>& outOffsets)
{
    if (sv.find("zones") == std::string_view::npos && sv.find("zonehighways") == std::string_view::npos) {
        return;
    }

    size_t cur = 0;
    while (cur < sv.size()) {
        size_t nextComment = sv.find("<!--", cur);
        size_t connStart = sv.find("<connection", cur);
        if (connStart == std::string_view::npos) break;

        if (nextComment != std::string_view::npos && nextComment < connStart) {
            size_t cEnd = sv.find("-->", nextComment + 4);
            if (cEnd == std::string_view::npos) break;
            cur = cEnd + 3;
            continue;
        }

        if (connStart + 11 < sv.size() && !isTagBoundaryChar(sv[connStart + 11])) {
            cur = connStart + 11;
            continue;
        }

        size_t openEnd = sv.find('>', connStart + 11);
        if (openEnd == std::string_view::npos) break;
        if (sv[openEnd - 1] == '/') {
            cur = openEnd + 1;
            continue;
        }

        std::string_view connAttrs = sv.substr(connStart + 11, openEnd - (connStart + 11));
        std::string_view refVal = extractAttrValue(connAttrs, "ref");
        if (!iequals(refVal, "zones") && !iequals(refVal, "zonehighways")) {
            cur = openEnd + 1;
            continue;
        }

        size_t connClose = findMatchingCloseTag(sv, openEnd + 1, "connection");
        std::string_view connBody = sv.substr(openEnd + 1, connClose - (openEnd + 1));
        cur = std::min(sv.size(), connClose + 13); // "</connection>"

        // Extract <macro ref="..."/> inside this connection
        size_t macroTag = connBody.find("<macro");
        if (macroTag == std::string_view::npos || (macroTag + 6 < connBody.size() && !isTagBoundaryChar(connBody[macroTag + 6]))) {
            continue;
        }
        size_t macroEnd = connBody.find('>', macroTag + 6);
        if (macroEnd == std::string_view::npos) continue;
        std::string_view macroRef = extractAttrValue(connBody.substr(macroTag + 6, macroEnd - (macroTag + 6)), "ref");
        if (macroRef.empty()) continue;

        // Extract <offset><position x="..." y="..." z="..."/></offset> inside this connection (before <macro>)
        std::string_view headerPart = connBody.substr(0, macroTag);
        size_t posTag = headerPart.find("<position");
        if (posTag == std::string_view::npos || (posTag + 9 < headerPart.size() && !isTagBoundaryChar(headerPart[posTag + 9]))) {
            continue;
        }
        size_t posEnd = headerPart.find('>', posTag + 9);
        if (posEnd == std::string_view::npos) continue;
        std::string_view posAttrs = headerPart.substr(posTag + 9, posEnd - (posTag + 9));

        Vector3 offset{0.0, 0.0, 0.0};
        auto parseAxis = [&](std::string_view axisName, double& dst) {
            std::string_view valSv = extractAttrValue(posAttrs, axisName);
            if (!valSv.empty()) {
                double v = 0.0;
                auto [p, ec] = std::from_chars(valSv.data(), valSv.data() + valSv.size(), v);
                if (ec == std::errc{}) dst = v;
            }
        };
        parseAxis("x", offset.x);
        parseAxis("y", offset.y);
        parseAxis("z", offset.z);

        outOffsets.emplace_back(toLowerCopy(macroRef), offset);
    }
}

bool shouldSkipMacroDir(std::string_view dirName) noexcept {
    return iequals(dirName, "t") ||
           iequals(dirName, "md") ||
           iequals(dirName, "aiscripts") ||
           iequals(dirName, "ui") ||
           iequals(dirName, "shadergl") ||
           iequals(dirName, "cutscenes") ||
           iequals(dirName, "sfx") ||
           iequals(dirName, "music") ||
           iequals(dirName, "textures");
}

void mergeJsonIntoDatabase(const nlohmann::json& j, MacroDatabase& db) {
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (it.key() == kOffsetsJsonKey && it.value().is_object()) {
            for (auto oIt = it.value().begin(); oIt != it.value().end(); ++oIt) {
                if (oIt.value().is_array() && oIt.value().size() == 3) {
                    Vector3 v{
                        oIt.value()[0].get<double>(),
                        oIt.value()[1].get<double>(),
                        oIt.value()[2].get<double>()
                    };
                    db.defaultOffsets[toLowerCopy(oIt.key())] = v;
                }
            }
        } else if (it.value().is_string()) {
            db.names[toLowerCopy(it.key())] = it.value().get<std::string>();
        }
    }
}

} // namespace

std::string resolveText(
    const std::string& input,
    const std::unordered_map<std::string, std::unordered_map<std::string, std::string>>& allTrans,
    int depth)
{
    return resolveTextInternal(input, allTrans, depth);
}

MacroDatabase loadMacroDatabase(const fs::path& filePath) {
    MacroDatabase db;

    try {
        nlohmann::json j = nlohmann::json::parse(defaultMacroMapJson);
        db.names.reserve(j.size() + 4096);
        db.defaultOffsets.reserve(1024);
        mergeJsonIntoDatabase(j, db);
    } catch (const std::exception& e) {
        std::cerr << "Warning: failed to parse embedded macro map: " << e.what() << std::endl;
    }

    std::error_code ec;
    if (fs::exists(filePath, ec) && !ec) {
        try {
            std::string raw;
            if (readFileFast(filePath, raw) && !raw.empty()) {
                nlohmann::json j = nlohmann::json::parse(raw);
                mergeJsonIntoDatabase(j, db);
            }
        } catch (const std::exception& e) {
            std::cerr << "Warning: failed to parse " << filePath.string() << ": " << e.what() << std::endl;
        }
    }

    return db;
}

std::unordered_map<std::string, std::string> loadMacroMap(const fs::path& filePath) {
    return loadMacroDatabase(filePath).names;
}

bool buildMacroMap(const fs::path& gameDataDir, const fs::path& outputFile) {
    std::error_code ec;
    if (!fs::exists(gameDataDir, ec) || ec) {
        std::cerr << "Game data directory does not exist: " << gameDataDir.string() << std::endl;
        return false;
    }

    std::vector<fs::path> mainL044Files;
    std::vector<fs::path> extL044Files;
    std::vector<fs::path> fallback0001Files;
    std::vector<fs::path> xmlCandidateFiles;

    std::cout << "[1/2] Indexing game data and English localization files in " << gameDataDir.string() << "..." << std::endl;

    for (auto it = fs::recursive_directory_iterator(gameDataDir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        if (it->is_directory(ec)) {
            std::string dirName = it->path().filename().string();
            if (iequals(dirName, "t")) {
                std::error_code tec;
                bool isMain = iequals(it->path().parent_path().filename().string(), "main");
                for (const auto& tEntry : fs::directory_iterator(it->path(), fs::directory_options::skip_permission_denied, tec)) {
                    if (!tEntry.is_regular_file(tec)) continue;
                    std::string fname = toLowerCopy(tEntry.path().filename().string());
                    if (fname.size() < 4 || fname.substr(fname.size() - 4) != ".xml") continue;

                    if (fname.find("0001-l044") != std::string::npos || fname.find("-l044.xml") != std::string::npos) {
                        if (isMain) mainL044Files.push_back(tEntry.path());
                        else extL044Files.push_back(tEntry.path());
                    } else if (fname == "0001.xml") {
                        fallback0001Files.push_back(tEntry.path());
                    }
                }
                it.disable_recursion_pending();
            } else if (shouldSkipMacroDir(dirName)) {
                it.disable_recursion_pending();
            }
            continue;
        }

        if (it->is_regular_file(ec)) {
            std::string ext = it->path().extension().string();
            if (iequals(ext, ".xml")) {
                xmlCandidateFiles.push_back(it->path());
            }
        }
    }

    std::sort(mainL044Files.begin(), mainL044Files.end());
    std::sort(extL044Files.begin(), extL044Files.end());
    std::sort(fallback0001Files.begin(), fallback0001Files.end());
    std::sort(xmlCandidateFiles.begin(), xmlCandidateFiles.end(), [&](const fs::path& a, const fs::path& b) {
        auto relA = a.lexically_relative(gameDataDir);
        auto relB = b.lexically_relative(gameDataDir);
        bool aMain = !relA.empty() && iequals(relA.begin()->string(), "main");
        bool bMain = !relB.empty() && iequals(relB.begin()->string(), "main");
        if (aMain != bMain) return aMain > bMain;
        return a < b;
    });

    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> allTrans;
    int locFiles = 0;
    int totalTransKeys = 0;
    std::string content;

    auto processLocList = [&](const std::vector<fs::path>& files, bool overwrite) {
        for (const auto& p : files) {
            if (!readFileFast(p, content)) continue;
            ++locFiles;
            parseLocalizationXml(content, allTrans, overwrite, totalTransKeys);
        }
    };

    processLocList(mainL044Files, true);
    processLocList(extL044Files, true);
    processLocList(fallback0001Files, false);

    std::cout << "[1/2] Localization complete! Loaded " << totalTransKeys << " translation entries across " << locFiles << " files.\n\n";

    const size_t totalFiles = xmlCandidateFiles.size();
    unsigned int hwThreads = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    std::cout << "[2/2] Resolving macro definitions & static zone offsets across " << totalFiles << " XML files (" << hwThreads << " threads)..." << std::endl;

    std::vector<std::vector<std::pair<std::string, std::string>>> perFileMappings(totalFiles);
    std::vector<std::vector<std::pair<std::string, Vector3>>> perFileOffsets(totalFiles);
    std::atomic<size_t> nextIdx{0};

    auto workerFn = [&]() {
        std::string threadBuf;
        threadBuf.reserve(64 * 1024);

        while (true) {
            size_t idx = nextIdx.fetch_add(1, std::memory_order_relaxed);
            if (idx >= totalFiles) break;

            if (!readFileFast(xmlCandidateFiles[idx], threadBuf)) continue;
            std::string_view sv(threadBuf);

            // Extract static zone & highway default offsets from sector connection tables
            extractSectorChildOffsets(sv, perFileOffsets[idx]);

            if (sv.find("<macro") == std::string_view::npos && sv.find("<dataset") == std::string_view::npos) {
                continue;
            }

            auto& outVec = perFileMappings[idx];
            size_t cur = 0;
            while (cur < sv.size()) {
                size_t nextComment = sv.find("<!--", cur);
                size_t macroPos    = sv.find("<macro", cur);
                size_t datasetPos  = sv.find("<dataset", cur);

                size_t tagStart = std::min(macroPos, datasetPos);
                if (tagStart == std::string_view::npos) break;

                if (nextComment != std::string_view::npos && nextComment < tagStart) {
                    size_t commentEnd = sv.find("-->", nextComment + 4);
                    if (commentEnd == std::string_view::npos) break;
                    cur = commentEnd + 3;
                    continue;
                }

                bool isDataset = (tagStart == datasetPos);
                size_t keywordLen = isDataset ? 8 : 6;
                if (tagStart + keywordLen < sv.size() && !isTagBoundaryChar(sv[tagStart + keywordLen])) {
                    cur = tagStart + keywordLen;
                    continue;
                }

                size_t openTagEnd = sv.find('>', tagStart + keywordLen);
                if (openTagEnd == std::string_view::npos) break;

                bool selfClosing = (sv[openTagEnd - 1] == '/');
                std::string_view openAttrs = sv.substr(tagStart + keywordLen, openTagEnd - (tagStart + keywordLen) - (selfClosing ? 1 : 0));
                std::string_view macroAttr = extractAttrValue(openAttrs, isDataset ? "macro" : "name");

                std::string_view tagName = isDataset ? "dataset" : "macro";
                std::string_view closeTag = isDataset ? "</dataset>" : "</macro>";
                size_t blockEnd = openTagEnd + 1;
                if (!selfClosing) {
                    blockEnd = findMatchingCloseTag(sv, openTagEnd + 1, tagName);
                }
                cur = selfClosing ? (openTagEnd + 1) : std::min(sv.size(), blockEnd + closeTag.size());

                if (macroAttr.empty()) continue;

                std::string_view body = sv.substr(openTagEnd + 1, blockEnd - (openTagEnd + 1));
                size_t idSearch = 0;
                std::string_view rawName;
                while (idSearch < body.size()) {
                    size_t idComment = body.find("<!--", idSearch);
                    size_t idTag = body.find("<identification", idSearch);
                    if (idTag == std::string_view::npos) break;
                    if (idComment != std::string_view::npos && idComment < idTag) {
                        size_t cEnd = body.find("-->", idComment + 4);
                        if (cEnd == std::string_view::npos) break;
                        idSearch = cEnd + 3;
                        continue;
                    }
                    size_t idEnd = body.find('>', idTag + 15);
                    if (idEnd == std::string_view::npos) break;
                    std::string_view idAttrs = body.substr(idTag + 15, idEnd - (idTag + 15));
                    rawName = extractAttrValue(idAttrs, "name");
                    if (!rawName.empty()) break;
                    idSearch = idEnd + 1;
                }

                if (rawName.empty()) continue;

                std::string resolved = resolveTextInternal(rawName, allTrans, 0);
                if (resolved.empty() || (resolved.front() == '{' && resolved.back() == '}')) {
                    continue;
                }

                std::string macroKey = toLowerCopy(macroAttr);
                std::string altMacro = macroKey;
                size_t altIdx = 0;
                while ((altIdx = altMacro.find("_sector_", altIdx)) != std::string::npos) {
                    altMacro.replace(altIdx, 8, "_sector");
                }
                if (altMacro != macroKey) {
                    outVec.emplace_back(std::move(altMacro), resolved);
                }
                outVec.emplace_back(std::move(macroKey), std::move(resolved));
            }
        }
    };

    std::vector<std::thread> workers;
    workers.reserve(hwThreads);
    for (unsigned int t = 0; t < hwThreads; ++t) {
        workers.emplace_back(workerFn);
    }
    for (auto& w : workers) {
        w.join();
    }

    std::unordered_map<std::string, std::string> macroMap;
    macroMap.reserve(4096);
    for (auto& vec : perFileMappings) {
        for (auto& [k, v] : vec) {
            macroMap[std::move(k)] = std::move(v);
        }
    }
    for (const auto& [k, v] : macroOverrides) {
        macroMap[k] = v;
    }

    std::unordered_map<std::string, Vector3> zoneOffsets;
    zoneOffsets.reserve(1024);
    for (auto& vec : perFileOffsets) {
        for (auto& [k, pos] : vec) {
            zoneOffsets[std::move(k)] = pos;
        }
    }

    std::cout << "\r[2/2] Complete! Mapped " << macroMap.size() << " macros and "
              << zoneOffsets.size() << " static zone/highway offsets.          \n";

    nlohmann::json outJson = macroMap;
    nlohmann::json offsetsJson = nlohmann::json::object();
    for (const auto& [k, pos] : zoneOffsets) {
        offsetsJson[k] = {pos.x, pos.y, pos.z};
    }
    outJson[std::string(kOffsetsJsonKey)] = std::move(offsetsJson);

    std::ofstream out(outputFile, std::ios::binary);
    if (!out) return false;
    out << outJson.dump(2);

    std::cout << "\nMacro map successfully built! Saved " << macroMap.size() << " names + "
              << zoneOffsets.size() << " static offsets to " << outputFile.string() << std::endl;
    return true;
}
