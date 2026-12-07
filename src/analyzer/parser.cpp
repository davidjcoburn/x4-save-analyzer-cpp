#include "parser.hpp"
#include "constants.hpp"
#include "progress.hpp"
#include "utils.hpp"
#include <zlib.h>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string stripUnderscoresLower(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        if (c != '_') out.push_back(asciiLower(c));
    }
    return out;
}

// Finds closing `>` outside single or double quotes, using fast `find('>')` when no quotes intervene.
size_t findTagEndQuoteAware(std::string_view sv, size_t start) noexcept {
    char inQuote = '\0';
    for (size_t i = start; i < sv.size(); ++i) {
        char c = sv[i];
        if (inQuote != '\0') {
            if (c == inQuote) inQuote = '\0';
        } else {
            if (c == '>') return i;
            if (c == '"' || c == '\'') inQuote = c;
        }
    }
    return std::string_view::npos;
}

struct PendingTarget {
    enum class Kind : uint8_t { Khaak, Ship, Unowned, Vault };
    Kind kind;
    size_t index;
};

struct CompFrame {
    size_t depth = 0;
    std::string id;
    std::string class_name;
    std::string macro;
    std::string code;
    Vector3 pos{0.0, 0.0, 0.0};
    bool has_pos = false;
    Vector3 movementReadPos{0.0, 0.0, 0.0};
    size_t movementSpaceIdx = 0;
    bool hasMovementReadPos = false;
    uint8_t pendingCount = 0;
    std::array<PendingTarget, 3> pending{};
};

struct ConnFrame {
    size_t depth = 0;
    Vector3 pendingPos{0.0, 0.0, 0.0};
    bool hasPendingPos = false;
};

} // namespace

X4SaveScanner::X4SaveScanner(
    const std::unordered_map<std::string, std::string>& map,
    const std::unordered_map<std::string, Vector3>& defaultOffsets)
{
    macroMap_.reserve(map.size());
    macroMapNoUnderscore_.reserve(map.size());
    for (const auto& [k, v] : map) {
        std::string lowerK = toLowerCopy(k);
        std::string noUnder = stripUnderscoresLower(lowerK);
        macroMap_.emplace(std::move(lowerK), v);
        macroMapNoUnderscore_.try_emplace(std::move(noUnder), v);
    }

    defaultOffsets_.reserve(defaultOffsets.size());
    for (const auto& [k, pos] : defaultOffsets) {
        defaultOffsets_.emplace(toLowerCopy(k), pos);
    }
}

bool X4SaveScanner::matchesShipQuery(const ScanResult& item, std::string_view query) const noexcept {
    if (query.empty()) return true;
    if (icontains(item.name, query) ||
        icontains(item.macro, query) ||
        icontains(item.code, query) ||
        icontains(item.id, query))
    {
        return true;
    }
    std::string_view mapped = lookupMacro(item.macro, false);
    return !mapped.empty() && icontains(mapped, query);
}

std::string_view X4SaveScanner::lookupMacro(std::string_view rawMacro, bool allowUnderscoreFallback) const {
    if (rawMacro.empty() || macroMap_.empty()) return {};

    char stackBuf[256];
    std::string heapBuf;
    std::string_view lowerSv;

    if (rawMacro.size() <= sizeof(stackBuf)) {
        for (size_t i = 0; i < rawMacro.size(); ++i) {
            stackBuf[i] = asciiLower(rawMacro[i]);
        }
        lowerSv = std::string_view(stackBuf, rawMacro.size());
    } else {
        heapBuf = toLowerCopy(rawMacro);
        lowerSv = heapBuf;
    }

    auto it = macroMap_.find(lowerSv);
    if (it != macroMap_.end()) {
        return it->second;
    }

    if (allowUnderscoreFallback) {
        char noUnderStack[256];
        if (lowerSv.size() <= sizeof(noUnderStack)) {
            size_t len = 0;
            for (char c : lowerSv) {
                if (c != '_') noUnderStack[len++] = c;
            }
            auto uIt = macroMapNoUnderscore_.find(std::string_view(noUnderStack, len));
            if (uIt != macroMapNoUnderscore_.end()) return uIt->second;
        } else {
            std::string noUnder = stripUnderscoresLower(lowerSv);
            auto uIt = macroMapNoUnderscore_.find(noUnder);
            if (uIt != macroMapNoUnderscore_.end()) return uIt->second;
        }
    }

    return {};
}

bool X4SaveScanner::lookupDefaultOffset(std::string_view rawMacro, Vector3& outPos) const {
    if (rawMacro.empty() || defaultOffsets_.empty()) return false;

    char stackBuf[256];
    std::string heapBuf;
    std::string_view lowerSv;

    if (rawMacro.size() <= sizeof(stackBuf)) {
        for (size_t i = 0; i < rawMacro.size(); ++i) {
            stackBuf[i] = asciiLower(rawMacro[i]);
        }
        lowerSv = std::string_view(stackBuf, rawMacro.size());
    } else {
        heapBuf = toLowerCopy(rawMacro);
        lowerSv = heapBuf;
    }

    auto it = defaultOffsets_.find(lowerSv);
    if (it != defaultOffsets_.end()) {
        outPos = it->second;
        return true;
    }
    return false;
}

namespace {

class StreamParserState {
public:
    StreamParserState(
        const X4SaveScanner& scanner,
        AnalysisResults& results,
        bool scanKhaak,
        bool scanUnowned,
        bool scanVaults,
        std::string_view shipQuery,
        bool collectAllShips)
        : scanner_(scanner),
          results_(results),
          scanKhaak_(scanKhaak),
          scanUnowned_(scanUnowned),
          scanVaults_(scanVaults),
          shipQuery_(shipQuery),
          collectAllShips_(collectAllShips)
    {
        compStack_.reserve(32);
        connStack_.reserve(32);
    }

    size_t consumeChunk(std::string_view chunk, bool isFinalChunk) {
        size_t pos = 0;
        const size_t len = chunk.size();

        if (inXmlComment_) {
            auto endComment = chunk.find("-->");
            if (endComment == std::string_view::npos) {
                if (isFinalChunk) {
                    inXmlComment_ = false;
                    return len;
                }
                return (len > 2) ? (len - 2) : 0;
            }
            inXmlComment_ = false;
            pos = endComment + 3;
        }

        while (pos < len) {
            size_t tagStart = chunk.find('<', pos);
            if (tagStart == std::string_view::npos) {
                return len;
            }

            if (tagStart + 4 <= len) {
                if (chunk[tagStart + 1] == '!' && chunk[tagStart + 2] == '-' && chunk[tagStart + 3] == '-') {
                    size_t commentEnd = chunk.find("-->", tagStart + 4);
                    if (commentEnd == std::string_view::npos) {
                        inXmlComment_ = true;
                        if (isFinalChunk) return len;
                        size_t safeConsume = std::max(tagStart + 4, len > 2 ? len - 2 : 0);
                        return std::min(len, safeConsume);
                    }
                    pos = commentEnd + 3;
                    continue;
                }
            } else if (!isFinalChunk) {
                return tagStart;
            }

            size_t tagEnd = findTagEndQuoteAware(chunk, tagStart + 1);
            if (tagEnd == std::string_view::npos) {
                return isFinalChunk ? len : tagStart;
            }

            std::string_view tagContent = chunk.substr(tagStart + 1, tagEnd - tagStart - 1);
            pos = tagEnd + 1;

            if (!tagContent.empty() && tagContent.back() == '\r') {
                tagContent.remove_suffix(1);
            }
            if (tagContent.empty() || tagContent[0] == '?' || tagContent[0] == '!') {
                continue;
            }

            processTag(tagContent);
        }

        return len;
    }

    void finishRemaining() {
        while (!compStack_.empty()) {
            finalizeComponent(compStack_.back(), compStack_.size() - 1);
            compStack_.pop_back();
        }
    }

private:
    void finalizeComponent(const CompFrame& frame, size_t frameIdx) {
        if (frame.pendingCount == 0) return;

        std::string sectorCode = "Unknown";
        std::string systemName = "Unknown";
        Vector3 sectorPos{0.0, 0.0, 0.0};
        bool foundSector = false;

        // Walk active hierarchy from `frameIdx` up to root `0`
        size_t i = frameIdx;
        while (true) {
            const CompFrame& anc = (i == frameIdx) ? frame : compStack_[i];

            if (anc.class_name == "sector" && !foundSector) {
                std::string_view mapped = scanner_.lookupMacro(anc.macro, true);
                if (!mapped.empty()) {
                    sectorCode = std::string(mapped);
                } else if (!anc.code.empty()) {
                    sectorCode = anc.code;
                } else if (!anc.macro.empty()) {
                    sectorCode = anc.macro;
                }
                foundSector = true;
                if (i == 0) break;
                --i;
                continue; // Do not add sector's own cluster offset into sector-relative position
            }

            if (anc.class_name == "cluster") {
                std::string_view mapped = scanner_.lookupMacro(anc.macro, true);
                if (!mapped.empty()) {
                    systemName = std::string(mapped);
                } else if (!anc.macro.empty()) {
                    systemName = anc.macro;
                }
            }

            if (!foundSector) {
                if (anc.hasMovementReadPos && anc.movementSpaceIdx < i) {
                    // Live out-of-sector/in-flight physics position relative to `compStack_[anc.movementSpaceIdx]`
                    sectorPos.x += anc.movementReadPos.x;
                    sectorPos.y += anc.movementReadPos.y;
                    sectorPos.z += anc.movementReadPos.z;
                    i = anc.movementSpaceIdx;
                    continue;
                }

                if (anc.has_pos) {
                    sectorPos.x += anc.pos.x;
                    sectorPos.y += anc.pos.y;
                    sectorPos.z += anc.pos.z;
                } else if (anc.class_name == "zone" || anc.class_name == "highway") {
                    // Static map zones & highways write `<offset default="1"/>` in saves and inherit
                    // their sector position from the universe map XMLs (`*sectors*.xml`).
                    Vector3 defPos;
                    if (scanner_.lookupDefaultOffset(anc.macro, defPos)) {
                        sectorPos.x += defPos.x;
                        sectorPos.y += defPos.y;
                        sectorPos.z += defPos.z;
                    }
                }
            }

            if (i == 0) break;
            --i;
        }

        for (uint8_t p = 0; p < frame.pendingCount; ++p) {
            const auto& target = frame.pending[p];
            ScanResult* dst = nullptr;
            switch (target.kind) {
                case PendingTarget::Kind::Khaak:   dst = &results_.khaak[target.index];   break;
                case PendingTarget::Kind::Ship:    dst = &results_.ships[target.index];   break;
                case PendingTarget::Kind::Unowned: dst = &results_.unowned[target.index]; break;
                case PendingTarget::Kind::Vault:   dst = &results_.vaults[target.index];  break;
            }
            if (dst) {
                dst->sector = sectorCode;
                dst->system = systemName;
                dst->pos    = sectorPos;
            }
        }
    }

    void processTag(std::string_view tagContent) {
        if (tagContent[0] == '/') {
            tagContent.remove_prefix(1);
            auto sp = tagContent.find_first_of(" \t\r\n");
            std::string_view tagName = (sp == std::string_view::npos) ? tagContent : tagContent.substr(0, sp);

            if (tagDepth_ > 0) --tagDepth_;

            if (!tagName.empty()) {
                switch (tagName[0]) {
                    case 'c':
                        if (tagName == "component") {
                            if (movementCompDepth_ > 0 && tagDepth_ < movementCompDepth_) {
                                movementCompDepth_ = 0;
                                activeReadDepth_ = 0;
                            }
                            if (!compStack_.empty()) {
                                finalizeComponent(compStack_.back(), compStack_.size() - 1);
                                compStack_.pop_back();
                            }
                        } else if (tagName == "connection") {
                            if (!connStack_.empty()) {
                                connStack_.pop_back();
                            }
                        }
                        break;
                    case 'o':
                        if (tagName == "offset" && offsetDepth_ > 0) {
                            --offsetDepth_;
                        }
                        break;
                    case 'm':
                        if (tagName == "movement" && movementCompDepth_ > 0 && tagDepth_ == movementCompDepth_) {
                            movementCompDepth_ = 0;
                            activeReadDepth_ = 0;
                        }
                        break;
                    case 'r':
                        if (tagName == "read" && activeReadDepth_ > 0 && tagDepth_ < activeReadDepth_) {
                            activeReadDepth_ = 0;
                        }
                        break;
                    default:
                        break;
                }
            }
            return;
        }

        bool isSelfClosing = (tagContent.back() == '/');
        if (isSelfClosing) {
            tagContent.remove_suffix(1);
        }

        auto spacePos = tagContent.find_first_of(" \t\r\n");
        std::string_view tagName = (spacePos == std::string_view::npos) ? tagContent : tagContent.substr(0, spacePos);
        if (tagName.empty()) return;

        const size_t currentTagDepth = tagDepth_;
        if (!isSelfClosing) {
            ++tagDepth_;
        }

        const char c0 = tagName[0];
        if (c0 != 'c' && c0 != 'p' && c0 != 'o' && c0 != 'm' && c0 != 'r' && c0 != 'a' && c0 != 'g' && c0 != 's') {
            return;
        }

        std::string_view attrs = (spacePos == std::string_view::npos) ? std::string_view{} : tagContent.substr(spacePos + 1);

        if (c0 == 'c') {
            if (tagName == "component") {
                handleComponent(attrs, isSelfClosing, currentTagDepth + 1);
            } else if (tagName == "connection") {
                if (!isSelfClosing) {
                    connStack_.push_back(ConnFrame{currentTagDepth + 1, {0.0, 0.0, 0.0}, false});
                }
            }
        } else if (c0 == 'p') {
            if (tagName == "position") {
                handlePosition(attrs, currentTagDepth);
            } else if (tagName == "player") {
                parseAttrs(attrs, [&](std::string_view k, std::string_view v) {
                    if (k == "name" && !results_.info.contains("Player")) {
                        results_.info["Player"] = unescapeXmlEntities(v);
                    } else if (k == "money" && !v.empty() && !results_.info.contains("Money")) {
                        results_.info["Money"] = std::string(v);
                    }
                });
            }
        } else if (c0 == 'o') {
            if (tagName == "offset" && !isSelfClosing) {
                ++offsetDepth_;
            }
        } else if (c0 == 'm') {
            if (tagName == "movement" && !isSelfClosing && !compStack_.empty()) {
                size_t compDepth = compStack_.back().depth;
                size_t connDepth = connStack_.empty() ? 0 : connStack_.back().depth;
                if (compDepth > connDepth && currentTagDepth == compDepth) {
                    movementCompDepth_ = compDepth;
                }
            }
        } else if (c0 == 'r') {
            // `<component><movement><position><read space="[zone_or_sector_id]">`
            if (tagName == "read" && !isSelfClosing && movementCompDepth_ > 0 && currentTagDepth == movementCompDepth_ + 2) {
                std::string_view readSpace;
                parseAttrs(attrs, [&](std::string_view k, std::string_view v) {
                    if (k == "space") readSpace = v;
                });
                if (!readSpace.empty()) {
                    // Only accept 3D Cartesian reference spaces (`zone` or `sector`), NOT `highway` (1D spline progress)
                    for (size_t idx = compStack_.size(); idx-- > 0;) {
                        const auto& anc = compStack_[idx];
                        if (!anc.id.empty() && anc.id == readSpace) {
                            if (anc.class_name == "zone" || anc.class_name == "sector") {
                                activeReadDepth_ = currentTagDepth + 1;
                                activeReadSpaceIdx_ = idx;
                            }
                            break;
                        }
                    }
                }
            }
        } else if (c0 == 'a') {
            if (tagName == "account" && !results_.info.contains("Money")) {
                parseAttrs(attrs, [&](std::string_view k, std::string_view v) {
                    if (k == "amount" && !v.empty() && !results_.info.contains("Money")) {
                        results_.info["Money"] = std::string(v);
                    }
                });
            }
        } else if (c0 == 'g') {
            if (tagName == "game" && !results_.info.contains("Game Time")) {
                parseAttrs(attrs, [&](std::string_view k, std::string_view v) {
                    if (k == "time") results_.info["Game Time"] = std::string(v);
                });
            }
        } else if (c0 == 's') {
            if (tagName == "save" && !results_.info.contains("Save Date")) {
                parseAttrs(attrs, [&](std::string_view k, std::string_view v) {
                    if (k == "date") results_.info["Save Date"] = std::string(v);
                });
            }
        }
    }

    void handlePosition(std::string_view attrs, size_t posDepth) {
        if (attrs.empty()) return;

        size_t compDepth = compStack_.empty() ? 0 : compStack_.back().depth;
        size_t connDepth = connStack_.empty() ? 0 : connStack_.back().depth;

        bool forConn = false;
        bool forComp = false;
        bool forMovementRead = false;

        if (activeReadDepth_ > 0 && compDepth == movementCompDepth_) {
            if (posDepth == activeReadDepth_ || (offsetDepth_ > 0 && posDepth == activeReadDepth_ + 1)) {
                forMovementRead = true;
            }
        } else if (connDepth > compDepth) {
            if (posDepth == connDepth || (offsetDepth_ > 0 && posDepth == connDepth + 1)) {
                forConn = true;
            }
        } else if (compDepth > 0) {
            if (posDepth == compDepth || (offsetDepth_ > 0 && posDepth == compDepth + 1)) {
                forComp = true;
            }
        }

        if (!forMovementRead && !forConn && !forComp) return;

        Vector3 parsed{0.0, 0.0, 0.0};
        bool anyCoord = false;
        parseAttrs(attrs, [&](std::string_view k, std::string_view v) {
            if (k != "x" && k != "y" && k != "z") return;
            double val = 0.0;
            auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), val);
            if (ec == std::errc{}) {
                if (k == "x") parsed.x = val;
                else if (k == "y") parsed.y = val;
                else if (k == "z") parsed.z = val;
                anyCoord = true;
            }
        });

        if (!anyCoord) return;

        if (forMovementRead) {
            auto& comp = compStack_.back();
            comp.movementReadPos = parsed;
            comp.movementSpaceIdx = activeReadSpaceIdx_;
            comp.hasMovementReadPos = true;
        } else if (forConn) {
            connStack_.back().pendingPos = parsed;
            connStack_.back().hasPendingPos = true;
        } else if (forComp) {
            auto& comp = compStack_.back();
            comp.pos.x += parsed.x;
            comp.pos.y += parsed.y;
            comp.pos.z += parsed.z;
            comp.has_pos = true;
        }
    }

    void handleComponent(std::string_view attrs, bool isSelfClosing, size_t innerDepth) {
        std::string_view compId, compClass, compMacro, compOwner, compCode, compName, compRead, compState;

        parseAttrs(attrs, [&](std::string_view k, std::string_view v) {
            if (k.empty()) return;
            switch (k[0]) {
                case 'i': if (k == "id")    compId = v;    break;
                case 'c':
                    if (k == "class") compClass = v;
                    else if (k == "code") compCode = v;
                    break;
                case 'm': if (k == "macro") compMacro = v; break;
                case 'o': if (k == "owner") compOwner = v; break;
                case 'n': if (k == "name")  compName = v;  break;
                case 'r': if (k == "read")  compRead = v;  break;
                case 's': if (k == "state") compState = v; break;
                default: break;
            }
        });

        CompFrame frame;
        frame.depth = innerDepth;
        if (compClass == "sector" || compClass == "cluster" || compClass == "zone" || compClass == "highway") {
            frame.id         = std::string(compId);
            frame.class_name = std::string(compClass);
            frame.macro      = std::string(compMacro);
            frame.code       = std::string(compCode);
        }

        if (!connStack_.empty()) {
            size_t parentCompDepth = compStack_.empty() ? 0 : compStack_.back().depth;
            if (connStack_.back().depth > parentCompDepth && connStack_.back().hasPendingPos) {
                frame.pos = connStack_.back().pendingPos;
                frame.has_pos = true;
                connStack_.back().pendingPos = {0.0, 0.0, 0.0};
                connStack_.back().hasPendingPos = false;
            }
        }

        const bool isWreck = iequals(compState, "wreck");

        auto resolveDisplayName = [&](std::string_view fallbackDefault = {}) -> std::string {
            std::string cleanName = unescapeXmlEntities(compName);
            std::string_view mapped = scanner_.lookupMacro(compMacro, false);
            if (!mapped.empty()) {
                if (cleanName.empty() || cleanName == compMacro) {
                    return std::string(mapped);
                }
                return cleanName;
            }
            if (!cleanName.empty()) return cleanName;
            if (!fallbackDefault.empty()) return std::string(fallbackDefault);
            return std::string(compMacro);
        };

        if (scanKhaak_ && !isWreck && isStationClass(compClass) && iequals(compOwner, "khaak")) {
            std::string_view khaakType;
            for (auto s : khaakHiveSubstr) {
                if (icontains(compMacro, s) || icontains(compName, s)) { khaakType = "Hive"; break; }
            }
            if (khaakType.empty()) {
                for (auto s : khaakNestSubstr) {
                    if (icontains(compMacro, s) || icontains(compName, s)) { khaakType = "Nest"; break; }
                }
            }
            if (khaakType.empty()) {
                for (auto s : khaakInstallationSubstr) {
                    if (icontains(compMacro, s) || icontains(compName, s)) { khaakType = "Installation"; break; }
                }
            }
            if (!khaakType.empty()) {
                ScanResult sr;
                sr.id         = std::string(compId);
                sr.type       = std::string(khaakType);
                sr.name       = resolveDisplayName();
                sr.class_name = std::string(compClass);
                sr.macro      = std::string(compMacro);
                sr.owner      = std::string(compOwner);
                sr.code       = std::string(compCode);
                sr.is_wreck   = isWreck;
                frame.pending[frame.pendingCount++] = {PendingTarget::Kind::Khaak, results_.khaak.size()};
                results_.khaak.push_back(std::move(sr));
            }
        }

        if (isShipClass(compClass) && !isWreck) {
            if (collectAllShips_ || !shipQuery_.empty()) {
                std::string_view mappedName = scanner_.lookupMacro(compMacro, false);
                bool matches = collectAllShips_ ||
                               icontains(compName, shipQuery_) ||
                               icontains(mappedName, shipQuery_) ||
                               icontains(compMacro, shipQuery_) ||
                               icontains(compCode, shipQuery_) ||
                               icontains(compId, shipQuery_);
                if (!matches && compName.find('&') != std::string_view::npos) {
                    std::string unescapedName = unescapeXmlEntities(compName);
                    matches = icontains(unescapedName, shipQuery_);
                }
                if (matches) {
                    ScanResult sr;
                    sr.id         = std::string(compId);
                    sr.name       = resolveDisplayName();
                    sr.class_name = std::string(compClass);
                    sr.macro      = std::string(compMacro);
                    sr.owner      = std::string(compOwner);
                    sr.code       = std::string(compCode);
                    sr.is_wreck   = isWreck;
                    frame.pending[frame.pendingCount++] = {PendingTarget::Kind::Ship, results_.ships.size()};
                    results_.ships.push_back(std::move(sr));
                }
            }

            if (scanUnowned_) {
                if (compOwner.empty() || iequals(compOwner, "ownerless") || iequals(compOwner, "none")) {
                    ScanResult sr;
                    sr.id         = std::string(compId);
                    sr.name       = resolveDisplayName();
                    sr.class_name = std::string(compClass);
                    sr.macro      = std::string(compMacro);
                    sr.owner      = compOwner.empty() ? "ownerless" : std::string(compOwner);
                    sr.code       = std::string(compCode);
                    sr.is_wreck   = isWreck;
                    frame.pending[frame.pendingCount++] = {PendingTarget::Kind::Unowned, results_.unowned.size()};
                    results_.unowned.push_back(std::move(sr));
                }
            }
        }

        if (scanVaults_ && isVaultClass(compClass)) {
            ScanResult sr;
            sr.id           = std::string(compId);
            sr.name         = compName.empty() ? resolveDisplayName("Data Vault") : unescapeXmlEntities(compName);
            sr.class_name   = std::string(compClass);
            sr.macro        = std::string(compMacro);
            sr.owner        = std::string(compOwner);
            sr.code         = std::string(compCode);
            sr.is_wreck     = isWreck;
            sr.is_decrypted = (compRead == "1" || iequals(compRead, "true"));
            frame.pending[frame.pendingCount++] = {PendingTarget::Kind::Vault, results_.vaults.size()};
            results_.vaults.push_back(std::move(sr));
        }

        if (isSelfClosing) {
            finalizeComponent(frame, compStack_.size());
        } else {
            compStack_.push_back(std::move(frame));
        }
    }

    const X4SaveScanner& scanner_;
    AnalysisResults& results_;
    bool scanKhaak_ = false;
    bool scanUnowned_ = false;
    bool scanVaults_ = false;
    std::string_view shipQuery_;
    bool collectAllShips_ = false;

    size_t tagDepth_ = 0;
    size_t offsetDepth_ = 0;
    size_t movementCompDepth_ = 0;
    size_t activeReadDepth_ = 0;
    size_t activeReadSpaceIdx_ = 0;
    bool inXmlComment_ = false;

    std::vector<CompFrame> compStack_;
    std::vector<ConnFrame> connStack_;
};

} // namespace

AnalysisResults X4SaveScanner::ScanStreamFromBuffer(
    std::string_view xmlContent,
    bool scanKhaak,
    bool scanUnowned,
    bool scanVaults,
    std::string_view shipSearchQuery,
    bool collectAllShips,
    size_t testChunkSize) const
{
    AnalysisResults results;
    StreamParserState state(*this, results, scanKhaak, scanUnowned, scanVaults, shipSearchQuery, collectAllShips);
    if (testChunkSize == 0 || testChunkSize >= xmlContent.size()) {
        state.consumeChunk(xmlContent, true);
    } else {
        std::string carry;
        size_t offset = 0;
        while (offset < xmlContent.size()) {
            size_t take = std::min(testChunkSize, xmlContent.size() - offset);
            carry.append(xmlContent.data() + offset, take);
            offset += take;
            bool eof = (offset >= xmlContent.size());
            size_t consumed = state.consumeChunk(carry, eof);
            carry.erase(0, consumed);
        }
    }
    state.finishRemaining();
    return results;
}

AnalysisResults X4SaveScanner::ScanStream(
    const fs::path& filePath,
    bool scanKhaak,
    bool scanUnowned,
    bool scanVaults,
    std::string_view shipSearchQuery,
    bool collectAllShips,
    bool showProgress) const
{
    AnalysisResults results;
    std::error_code ec;
    const auto fileSize = fs::file_size(filePath, ec);
    const size_t totalDiskBytes = ec ? 0 : static_cast<size_t>(fileSize);

    StreamParserState state(*this, results, scanKhaak, scanUnowned, scanVaults, shipSearchQuery, collectAllShips);

    constexpr size_t kChunkSize = 512 * 1024;
    std::vector<char> buffer(kChunkSize * 2);
    size_t carryLen = 0;

    std::string ext = toLowerCopy(filePath.extension().string());
    if (ext == ".gz") {
#ifdef _WIN32
        gzFile gz = gzopen_w(filePath.wstring().c_str(), "rb");
#else
        gzFile gz = gzopen(filePath.string().c_str(), "rb");
#endif
        if (!gz) {
            results.success = false;
            results.error = "Failed to open gzip file: " + filePath.string();
            std::cerr << results.error << std::endl;
            return results;
        }
        gzbuffer(gz, 256 * 1024);

        size_t totalUncompressed = 0;
        size_t nextProgressBytes = 8 * 1024 * 1024;

        while (true) {
            if (carryLen + kChunkSize > buffer.size()) {
                buffer.resize(carryLen + kChunkSize);
            }
            int r = gzread(gz, buffer.data() + carryLen, static_cast<unsigned int>(kChunkSize));
            if (r < 0) {
                int errNum = 0;
                const char* errMsg = gzerror(gz, &errNum);
                results.success = false;
                results.error = std::string("Gzip read error: ") + (errMsg ? errMsg : "unknown");
                std::cerr << "\n" << results.error << std::endl;
                gzclose(gz);
                return results;
            }

            bool eof = (r == 0);
            size_t available = carryLen + static_cast<size_t>(r);
            totalUncompressed += static_cast<size_t>(r);

            size_t consumed = state.consumeChunk(std::string_view(buffer.data(), available), eof);
            carryLen = available - consumed;
            if (carryLen > 0 && consumed > 0) {
                std::memmove(buffer.data(), buffer.data() + consumed, carryLen);
            }

            if (showProgress && totalUncompressed >= nextProgressBytes) {
                z_off_t compOffset = gzoffset(gz);
                if (totalDiskBytes > 0 && compOffset > 0) {
                    ProgressBar::update(static_cast<size_t>(compOffset), totalDiskBytes);
                } else {
                    ProgressBar::update(totalUncompressed);
                }
                nextProgressBytes = totalUncompressed + (8 * 1024 * 1024);
            }

            if (eof) break;
        }

        gzclose(gz);
        state.finishRemaining();
        if (showProgress) ProgressBar::finish();
    } else {
        std::ifstream file(filePath, std::ios::binary);
        if (!file) {
            results.success = false;
            results.error = "Failed to open file: " + filePath.string();
            std::cerr << results.error << std::endl;
            return results;
        }

        size_t bytesRead = 0;
        size_t nextProgressBytes = 8 * 1024 * 1024;

        while (true) {
            if (carryLen + kChunkSize > buffer.size()) {
                buffer.resize(carryLen + kChunkSize);
            }
            file.read(buffer.data() + carryLen, static_cast<std::streamsize>(kChunkSize));
            auto got = static_cast<size_t>(file.gcount());
            bool eof = (got == 0 || file.eof());

            size_t available = carryLen + got;
            bytesRead += got;

            size_t consumed = state.consumeChunk(std::string_view(buffer.data(), available), eof);
            carryLen = available - consumed;
            if (carryLen > 0 && consumed > 0) {
                std::memmove(buffer.data(), buffer.data() + consumed, carryLen);
            }

            if (showProgress && bytesRead >= nextProgressBytes) {
                ProgressBar::update(bytesRead, totalDiskBytes);
                nextProgressBytes = bytesRead + (8 * 1024 * 1024);
            }

            if (eof && got == 0) break;
            if (!file && !file.eof()) {
                results.success = false;
                results.error = "File read error while reading: " + filePath.string();
                std::cerr << "\n" << results.error << std::endl;
                return results;
            }
            if (eof) break;
        }

        state.finishRemaining();
        if (showProgress) ProgressBar::finish();
    }

    return results;
}
