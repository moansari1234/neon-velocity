#include "progression/SaveManager.hpp"

#include "audio/OfflineBeatAnalyzer.hpp"
#include "gameplay/Catalog.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace neon {

namespace {

constexpr const char* kStarterVehicleId = "vector84";
constexpr const char* kStarterMapId = "outrun_sunset";
constexpr const char* kStarterPaletteId = "outrun_classic";
constexpr std::size_t kMaxSafeHashLen = 200;

bool readFileToString(const std::filesystem::path& path, std::string& outContent) {
    outContent.clear();
    FILE* fp = std::fopen(path.string().c_str(), "rb");
    if (!fp) {
        return false;
    }

    std::array<char, 8192> buf{};
    while (true) {
        const std::size_t bytesRead = std::fread(buf.data(), 1, buf.size(), fp);
        if (bytesRead == 0u) {
            break;
        }
        outContent.append(buf.data(), bytesRead);
    }
    const bool hasReadError = (std::ferror(fp) != 0);
    std::fclose(fp);
    return !hasReadError && !outContent.empty();
}

bool writeFileAtomic(const std::filesystem::path& dst, const std::string& payload) {
    std::error_code ec;
    if (dst.has_parent_path()) {
        std::filesystem::create_directories(dst.parent_path(), ec);
        if (ec) {
            return false;
        }
    }

    const std::filesystem::path tmp(dst.string() + ".tmp");
    FILE* fp = std::fopen(tmp.string().c_str(), "wb");
    if (!fp) {
        return false;
    }

    const bool writeOk =
        payload.empty() || (std::fwrite(payload.data(), 1, payload.size(), fp) == payload.size());
    const int flushRes = std::fflush(fp);
    const int closeRes = std::fclose(fp);
    if (!writeOk || flushRes != 0 || closeRes != 0) {
        std::filesystem::remove(tmp, ec);
        return false;
    }

    std::filesystem::rename(tmp, dst, ec);
    if (ec) {
        std::error_code rmEc;
        std::filesystem::remove(dst, rmEc);
        ec.clear();
        std::filesystem::rename(tmp, dst, ec);
        if (ec) {
            std::filesystem::remove(tmp, rmEc);
            return false;
        }
    }
    return true;
}

const nlohmann::json* findField(const nlohmann::json& obj, const char* key) noexcept {
    if (!obj.is_object()) {
        return nullptr;
    }
    const auto it = obj.find(key);
    if (it == obj.end()) {
        return nullptr;
    }
    return &(*it);
}

bool tryReadU64(const nlohmann::json& val, uint64_t& out) noexcept {
    if (val.is_boolean()) {
        return false;
    }
    if (val.is_number_unsigned()) {
        out = val.get<uint64_t>();
        return true;
    }
    if (val.is_number_integer()) {
        const int64_t signedVal = val.get<int64_t>();
        if (signedVal < 0) {
            return false;
        }
        out = static_cast<uint64_t>(signedVal);
        return true;
    }
    return false;
}

uint64_t readU64(const nlohmann::json& obj, const char* key, uint64_t fallback) noexcept {
    const nlohmann::json* field = findField(obj, key);
    if (!field) {
        return fallback;
    }
    uint64_t out = fallback;
    return tryReadU64(*field, out) ? out : fallback;
}

uint32_t readU32(const nlohmann::json& obj, const char* key, uint32_t fallback) noexcept {
    const nlohmann::json* field = findField(obj, key);
    if (!field) {
        return fallback;
    }
    uint64_t val = 0;
    if (!tryReadU64(*field, val) || val > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())) {
        return fallback;
    }
    return static_cast<uint32_t>(val);
}

int32_t readI32(const nlohmann::json& obj, const char* key, int32_t fallback) noexcept {
    const nlohmann::json* field = findField(obj, key);
    if (!field || field->is_boolean()) {
        return fallback;
    }
    if (field->is_number_unsigned()) {
        const uint64_t u = field->get<uint64_t>();
        const uint64_t clamped =
            std::min<uint64_t>(u, static_cast<uint64_t>(std::numeric_limits<int32_t>::max()));
        return static_cast<int32_t>(clamped);
    }
    if (field->is_number_integer()) {
        const int64_t s = field->get<int64_t>();
        const int64_t clamped = std::clamp<int64_t>(
            s,
            static_cast<int64_t>(std::numeric_limits<int32_t>::min()),
            static_cast<int64_t>(std::numeric_limits<int32_t>::max()));
        return static_cast<int32_t>(clamped);
    }
    return fallback;
}

bool tryReadDouble(const nlohmann::json& val, double& out) noexcept {
    if (val.is_boolean()) {
        return false;
    }
    double raw = 0.0;
    if (val.is_number_float()) {
        raw = val.get<double>();
    } else if (val.is_number_unsigned()) {
        raw = static_cast<double>(val.get<uint64_t>());
    } else if (val.is_number_integer()) {
        raw = static_cast<double>(val.get<int64_t>());
    } else {
        return false;
    }
    if (!std::isfinite(raw)) {
        return false;
    }
    out = raw;
    return true;
}

double readDouble(const nlohmann::json& obj, const char* key, double fallback) noexcept {
    const nlohmann::json* field = findField(obj, key);
    if (!field) {
        return fallback;
    }
    double val = fallback;
    return tryReadDouble(*field, val) ? val : fallback;
}

float readFloat(const nlohmann::json& obj, const char* key, float fallback) noexcept {
    const nlohmann::json* field = findField(obj, key);
    if (!field) {
        return fallback;
    }
    double d = 0.0;
    if (!tryReadDouble(*field, d)) {
        return fallback;
    }
    const float f = static_cast<float>(d);
    return std::isfinite(f) ? f : fallback;
}

bool readBool(const nlohmann::json& obj, const char* key, bool fallback) noexcept {
    const nlohmann::json* field = findField(obj, key);
    if (!field || !field->is_boolean()) {
        return fallback;
    }
    return field->get<bool>();
}

std::string readString(const nlohmann::json& obj, const char* key, const std::string& fallback) {
    const nlohmann::json* field = findField(obj, key);
    if (!field || !field->is_string()) {
        return fallback;
    }
    return field->get_ref<const std::string&>();
}

void readStringArray(const nlohmann::json& obj, const char* key, std::vector<std::string>& out) {
    const nlohmann::json* field = findField(obj, key);
    if (!field || !field->is_array()) {
        return;
    }
    out.clear();
    out.reserve(field->size());
    for (const auto& item : *field) {
        if (item.is_string()) {
            const std::string& s = item.get_ref<const std::string&>();
            if (!s.empty()) {
                out.push_back(s);
            }
        }
    }
}

bool containsString(const std::vector<std::string>& list, std::string_view target) noexcept {
    for (const auto& item : list) {
        if (item == target) {
            return true;
        }
    }
    return false;
}

template <typename ValidatorFn>
void sanitizeUnlockedList(std::vector<std::string>& list,
                          const char* starterId,
                          ValidatorFn isValidId) {
    std::vector<std::string> clean;
    clean.reserve(list.size() + 1u);
    clean.emplace_back(starterId);

    for (const auto& id : list) {
        if (id.empty() || !isValidId(id)) {
            continue;
        }
        if (!containsString(clean, id)) {
            clean.push_back(id);
        }
    }
    list = std::move(clean);
}

void sanitizeUniqueStringList(std::vector<std::string>& list, std::size_t maxCount) {
    std::vector<std::string> clean;
    clean.reserve(std::min(list.size(), maxCount == 0u ? list.size() : maxCount));
    for (const auto& entry : list) {
        if (entry.empty()) {
            continue;
        }
        if (!containsString(clean, entry)) {
            clean.push_back(entry);
            if (maxCount > 0u && clean.size() >= maxCount) {
                break;
            }
        }
    }
    list = std::move(clean);
}

bool isValidRankString(std::string_view rank) noexcept {
    return rank == "D" || rank == "C" || rank == "B" || rank == "A" || rank == "S" || rank == "S+";
}

std::string sanitizeCacheHash(std::string_view rawHash) {
    if (rawHash.empty()) {
        return {};
    }
    std::string out;
    out.reserve(std::min(rawHash.size(), kMaxSafeHashLen));
    for (char ch : rawHash) {
        if (out.size() >= kMaxSafeHashLen) {
            break;
        }
        const bool isAlphaNum =
            (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
        if (isAlphaNum || ch == '_' || ch == '-') {
            out.push_back(ch);
        } else {
            out.push_back('_');
        }
    }
    return out;
}

RecentLocalTrack sanitizeLocalTrack(const RecentLocalTrack& raw) {
    RecentLocalTrack clean = raw;
    if (!std::isfinite(clean.bpm) || clean.bpm <= 0.0f) {
        clean.bpm = 120.0f;
    } else {
        clean.bpm = std::clamp(clean.bpm, 40.0f, 300.0f);
    }
    if (!std::isfinite(clean.durationSec) || clean.durationSec < 0.0) {
        clean.durationSec = 0.0;
    }
    return clean;
}

ControlScheme decodeControlScheme(const nlohmann::json& obj, ControlScheme fallback) noexcept {
    const nlohmann::json* field = findField(obj, "controlScheme");
    if (!field) {
        return fallback;
    }
    if (field->is_string()) {
        const std::string& s = field->get_ref<const std::string&>();
        if (s == "Swipe" || s == "swipe") return ControlScheme::Swipe;
        if (s == "SplitTap" || s == "split_tap") return ControlScheme::SplitTap;
        if (s == "DirectDrag" || s == "direct_drag") return ControlScheme::DirectDrag;
        return fallback;
    }
    uint64_t val = 0;
    if (tryReadU64(*field, val) && val <= static_cast<uint64_t>(ControlScheme::DirectDrag)) {
        return static_cast<ControlScheme>(val);
    }
    return fallback;
}

GraphicsTier decodeGraphicsTier(const nlohmann::json& obj, GraphicsTier fallback) noexcept {
    const nlohmann::json* field = findField(obj, "graphicsTier");
    if (!field) {
        return fallback;
    }
    if (field->is_string()) {
        const std::string& s = field->get_ref<const std::string&>();
        if (s == "Low" || s == "low") return GraphicsTier::Low;
        if (s == "Medium" || s == "medium") return GraphicsTier::Medium;
        if (s == "High" || s == "high") return GraphicsTier::High;
        return fallback;
    }
    uint64_t val = 0;
    if (tryReadU64(*field, val) && val <= static_cast<uint64_t>(GraphicsTier::High)) {
        return static_cast<GraphicsTier>(val);
    }
    return fallback;
}

nlohmann::json serializeProfile(const PlayerProfile& profile) {
    nlohmann::json root = nlohmann::json::object();
    root["schemaVersion"] = SaveManager::kCurrentSchemaVersion;
    root["credits"] = profile.credits;
    root["xp"] = profile.xp;
    root["level"] = profile.level;
    root["unlockedVehicles"] = profile.unlockedVehicles;
    root["unlockedMaps"] = profile.unlockedMaps;
    root["unlockedPalettes"] = profile.unlockedPalettes;

    root["equipped"] = {
        {"vehicleId", profile.equipped.vehicleId},
        {"mapId", profile.equipped.mapId},
        {"paletteId", profile.equipped.paletteId},
        {"vehicleColors",
         {
             {"primaryRgba", profile.equipped.vehicleColors.primaryRgba},
             {"trimRgba", profile.equipped.vehicleColors.trimRgba},
             {"rimRgba", profile.equipped.vehicleColors.rimRgba},
             {"trailRgba", profile.equipped.vehicleColors.trailRgba},
         }},
    };

    root["settings"] = {
        {"controlScheme", static_cast<uint32_t>(profile.settings.controlScheme)},
        {"swipeSensitivity", profile.settings.swipeSensitivity},
        {"latencyMs", profile.settings.latencyMs},
        {"masterVol", profile.settings.masterVol},
        {"sfxVol", profile.settings.sfxVol},
        {"graphicsTier", static_cast<uint32_t>(profile.settings.graphicsTier)},
        {"showFps", profile.settings.showFps},
    };

    nlohmann::json scoresJson = nlohmann::json::object();
    for (const auto& [trackHash, score] : profile.highScores) {
        if (trackHash.empty()) {
            continue;
        }
        scoresJson[trackHash] = {
            {"bestScore", score.bestScore},
            {"bestRank", score.bestRank},
            {"maxCombo", score.maxCombo},
            {"bestAccuracy", score.bestAccuracy},
        };
    }
    root["highScores"] = std::move(scoresJson);
    root["recentYouTubeUrls"] = profile.recentYouTubeUrls;
    root["recentTrackHashes"] = profile.recentTrackHashes;
    root["clearedBuiltInTracks"] = profile.clearedBuiltInTracks;

    nlohmann::json localTracksJson = nlohmann::json::array();
    for (const auto& track : profile.recentLocalTracks) {
        localTracksJson.push_back({
            {"filePath", track.filePath},
            {"displayName", track.displayName},
            {"idHash", track.idHash},
            {"bpm", track.bpm},
            {"durationSec", track.durationSec},
        });
    }
    root["recentLocalTracks"] = std::move(localTracksJson);
    return root;
}

}  // namespace

bool SaveManager::init(const std::string& internalDataDir, const std::string& cacheDir) {
    initialized_ = false;
    internalDataDir_.clear();
    cacheDir_.clear();
    profilePath_.clear();

    if (internalDataDir.empty()) {
        return false;
    }

    std::error_code ec;
    const std::filesystem::path dataRoot(internalDataDir);
    std::filesystem::create_directories(dataRoot, ec);
    if (ec) {
        return false;
    }

    if (!cacheDir.empty()) {
        const std::filesystem::path beatmapsDir = std::filesystem::path(cacheDir) / "beatmaps";
        std::filesystem::create_directories(beatmapsDir, ec);
        if (ec) {
            return false;
        }
        cacheDir_ = cacheDir;
    }

    internalDataDir_ = internalDataDir;
    profilePath_ = (dataRoot / "profile.json").string();
    initialized_ = true;
    return true;
}

bool SaveManager::load(PlayerProfile& outProfile) {
    outProfile = PlayerProfile{};
    if (!initialized_ || profilePath_.empty()) {
        sanitizeProfile(outProfile);
        return false;
    }

    std::string content;
    if (!readFileToString(std::filesystem::path(profilePath_), content)) {
        sanitizeProfile(outProfile);
        return false;
    }

    const nlohmann::json j = nlohmann::json::parse(content, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        outProfile = PlayerProfile{};
        sanitizeProfile(outProfile);
        return false;
    }

    const nlohmann::json* schemaField = findField(j, "schemaVersion");
    if (!schemaField || schemaField->is_boolean() || !schemaField->is_number_integer()) {
        outProfile = PlayerProfile{};
        sanitizeProfile(outProfile);
        return false;
    }
    uint64_t parsedSchema = 0;
    if (!tryReadU64(*schemaField, parsedSchema) || parsedSchema != kCurrentSchemaVersion) {
        outProfile = PlayerProfile{};
        sanitizeProfile(outProfile);
        return false;
    }

    outProfile.schemaVersion = kCurrentSchemaVersion;
    outProfile.credits = readU64(j, "credits", 0);
    outProfile.xp = readU64(j, "xp", 0);
    outProfile.level = readU32(j, "level", 1);

    readStringArray(j, "unlockedVehicles", outProfile.unlockedVehicles);
    readStringArray(j, "unlockedMaps", outProfile.unlockedMaps);
    readStringArray(j, "unlockedPalettes", outProfile.unlockedPalettes);

    if (const nlohmann::json* eq = findField(j, "equipped"); eq && eq->is_object()) {
        outProfile.equipped.vehicleId = readString(*eq, "vehicleId", kStarterVehicleId);
        outProfile.equipped.mapId = readString(*eq, "mapId", kStarterMapId);
        outProfile.equipped.paletteId = readString(*eq, "paletteId", kStarterPaletteId);

        if (const nlohmann::json* vc = findField(*eq, "vehicleColors"); vc && vc->is_object()) {
            const VehicleColorCustomization defaults{};
            outProfile.equipped.vehicleColors.primaryRgba =
                readU32(*vc, "primaryRgba", defaults.primaryRgba);
            outProfile.equipped.vehicleColors.trimRgba =
                readU32(*vc, "trimRgba", defaults.trimRgba);
            outProfile.equipped.vehicleColors.rimRgba =
                readU32(*vc, "rimRgba", defaults.rimRgba);
            outProfile.equipped.vehicleColors.trailRgba =
                readU32(*vc, "trailRgba", defaults.trailRgba);
        }
    }

    if (const nlohmann::json* st = findField(j, "settings"); st && st->is_object()) {
        const ProfileSettings defaults{};
        outProfile.settings.controlScheme = decodeControlScheme(*st, defaults.controlScheme);
        outProfile.settings.swipeSensitivity =
            readFloat(*st, "swipeSensitivity", defaults.swipeSensitivity);
        outProfile.settings.latencyMs = readI32(*st, "latencyMs", defaults.latencyMs);
        outProfile.settings.masterVol = readFloat(*st, "masterVol", defaults.masterVol);
        outProfile.settings.sfxVol = readFloat(*st, "sfxVol", defaults.sfxVol);
        outProfile.settings.graphicsTier = decodeGraphicsTier(*st, defaults.graphicsTier);
        outProfile.settings.showFps = readBool(*st, "showFps", defaults.showFps);
    }

    if (const nlohmann::json* hsObj = findField(j, "highScores"); hsObj && hsObj->is_object()) {
        outProfile.highScores.clear();
        for (auto it = hsObj->begin(); it != hsObj->end(); ++it) {
            if (it.key().empty() || !it.value().is_object()) {
                continue;
            }
            const nlohmann::json& entry = it.value();
            TrackHighScore score;
            score.bestScore = readU64(entry, "bestScore", 0);
            score.bestRank = readString(entry, "bestRank", "D");
            score.maxCombo = readU32(entry, "maxCombo", 0);
            score.bestAccuracy = readFloat(entry, "bestAccuracy", 0.0f);
            outProfile.highScores.emplace(it.key(), std::move(score));
        }
    }

    readStringArray(j, "recentYouTubeUrls", outProfile.recentYouTubeUrls);
    readStringArray(j, "recentTrackHashes", outProfile.recentTrackHashes);
    readStringArray(j, "clearedBuiltInTracks", outProfile.clearedBuiltInTracks);

    if (const nlohmann::json* ltArr = findField(j, "recentLocalTracks");
        ltArr && ltArr->is_array()) {
        outProfile.recentLocalTracks.clear();
        outProfile.recentLocalTracks.reserve(ltArr->size());
        for (const auto& item : *ltArr) {
            if (!item.is_object()) {
                continue;
            }
            RecentLocalTrack track;
            track.filePath = readString(item, "filePath", "");
            if (track.filePath.empty()) {
                continue;
            }
            track.displayName = readString(item, "displayName", "");
            track.idHash = readString(item, "idHash", "");
            track.bpm = readFloat(item, "bpm", 120.0f);
            track.durationSec = readDouble(item, "durationSec", 0.0);
            outProfile.recentLocalTracks.push_back(std::move(track));
        }
    }

    sanitizeProfile(outProfile);
    return true;
}

bool SaveManager::saveAtomic(const PlayerProfile& profile) {
    if (!initialized_ || profilePath_.empty()) {
        return false;
    }

    PlayerProfile clean = profile;
    sanitizeProfile(clean);

    const nlohmann::json j = serializeProfile(clean);
    const std::string payload = j.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
    return writeFileAtomic(std::filesystem::path(profilePath_), payload);
}

bool SaveManager::resetProfile(PlayerProfile& outFreshProfile) {
    outFreshProfile = PlayerProfile{};
    sanitizeProfile(outFreshProfile);
    if (!initialized_) {
        return false;
    }
    return saveAtomic(outFreshProfile);
}

bool SaveManager::cacheBeatMap(const BeatMap& beatMap) {
    if (!initialized_ || cacheDir_.empty() || beatMap.metadata.idHash.empty()) {
        return false;
    }
    const std::string safeHash = sanitizeCacheHash(beatMap.metadata.idHash);
    if (safeHash.empty()) {
        return false;
    }
    const std::filesystem::path cachePath =
        std::filesystem::path(cacheDir_) / "beatmaps" / (safeHash + ".json");
    return OfflineBeatAnalyzer::saveBeatMapJson(beatMap, cachePath.string());
}

bool SaveManager::loadCachedBeatMap(const std::string& trackHash, BeatMap& outBeatMap) {
    outBeatMap = BeatMap{};
    if (!initialized_ || cacheDir_.empty() || trackHash.empty()) {
        return false;
    }
    const std::string safeHash = sanitizeCacheHash(trackHash);
    if (safeHash.empty()) {
        return false;
    }
    const std::filesystem::path cachePath =
        std::filesystem::path(cacheDir_) / "beatmaps" / (safeHash + ".json");
    return OfflineBeatAnalyzer::loadBeatMapJson(cachePath.string(), outBeatMap);
}

void SaveManager::sanitizeProfile(PlayerProfile& profile) {
    profile.schemaVersion = kCurrentSchemaVersion;
    if (profile.level < 1u) {
        profile.level = 1u;
    }

    // Clamp & validate settings (reject NaN/Inf to defaults)
    const ProfileSettings defaults{};
    if (static_cast<uint8_t>(profile.settings.controlScheme) >
        static_cast<uint8_t>(ControlScheme::DirectDrag)) {
        profile.settings.controlScheme = defaults.controlScheme;
    }
    if (!std::isfinite(profile.settings.swipeSensitivity)) {
        profile.settings.swipeSensitivity = defaults.swipeSensitivity;
    } else {
        profile.settings.swipeSensitivity =
            std::clamp(profile.settings.swipeSensitivity, 0.5f, 2.0f);
    }
    profile.settings.latencyMs = std::clamp(profile.settings.latencyMs, -200, 200);
    if (!std::isfinite(profile.settings.masterVol)) {
        profile.settings.masterVol = defaults.masterVol;
    } else {
        profile.settings.masterVol = std::clamp(profile.settings.masterVol, 0.0f, 1.0f);
    }
    if (!std::isfinite(profile.settings.sfxVol)) {
        profile.settings.sfxVol = defaults.sfxVol;
    } else {
        profile.settings.sfxVol = std::clamp(profile.settings.sfxVol, 0.0f, 1.0f);
    }
    if (static_cast<uint8_t>(profile.settings.graphicsTier) >
        static_cast<uint8_t>(GraphicsTier::High)) {
        profile.settings.graphicsTier = defaults.graphicsTier;
    }

    // Validate unlocked catalog lists & ensure starter items are always unlocked
    sanitizeUnlockedList(profile.unlockedVehicles, kStarterVehicleId, [](const std::string& id) {
        return Catalog::findVehicleByStringId(id).has_value();
    });
    sanitizeUnlockedList(profile.unlockedMaps, kStarterMapId, [](const std::string& id) {
        return Catalog::findMapByStringId(id).has_value();
    });
    sanitizeUnlockedList(profile.unlockedPalettes, kStarterPaletteId, [](const std::string& id) {
        return Catalog::findPaletteByStringId(id).has_value();
    });

    // Validate equipped IDs are valid catalog items AND unlocked
    if (!Catalog::findVehicleByStringId(profile.equipped.vehicleId).has_value() ||
        !containsString(profile.unlockedVehicles, profile.equipped.vehicleId)) {
        profile.equipped.vehicleId = kStarterVehicleId;
    }
    if (!Catalog::findMapByStringId(profile.equipped.mapId).has_value() ||
        !containsString(profile.unlockedMaps, profile.equipped.mapId)) {
        profile.equipped.mapId = kStarterMapId;
    }
    if (!Catalog::findPaletteByStringId(profile.equipped.paletteId).has_value() ||
        !containsString(profile.unlockedPalettes, profile.equipped.paletteId)) {
        profile.equipped.paletteId = kStarterPaletteId;
    }

    // Sanitize high scores
    for (auto it = profile.highScores.begin(); it != profile.highScores.end();) {
        if (it->first.empty()) {
            it = profile.highScores.erase(it);
            continue;
        }
        TrackHighScore& score = it->second;
        if (!isValidRankString(score.bestRank)) {
            score.bestRank = "D";
        }
        if (!std::isfinite(score.bestAccuracy)) {
            score.bestAccuracy = 0.0f;
        } else {
            score.bestAccuracy = std::clamp(score.bestAccuracy, 0.0f, 1.0f);
        }
        ++it;
    }

    // Sanitize recent lists & sliding 3-run hash history
    sanitizeUniqueStringList(profile.recentYouTubeUrls, kMaxRecentYouTubeUrls);
    sanitizeUniqueStringList(profile.clearedBuiltInTracks, 0);

    {
        std::vector<std::string> cleanHashes;
        cleanHashes.reserve(std::min(profile.recentTrackHashes.size(), kMaxRecentTrackHashes));
        for (const auto& h : profile.recentTrackHashes) {
            if (h.empty()) {
                continue;
            }
            cleanHashes.push_back(h);
            if (cleanHashes.size() >= kMaxRecentTrackHashes) {
                break;
            }
        }
        profile.recentTrackHashes = std::move(cleanHashes);
    }

    {
        std::vector<RecentLocalTrack> cleanTracks;
        cleanTracks.reserve(std::min(profile.recentLocalTracks.size(), kMaxRecentLocalTracks));
        for (const auto& raw : profile.recentLocalTracks) {
            if (raw.filePath.empty()) {
                continue;
            }
            bool duplicate = false;
            for (const auto& existing : cleanTracks) {
                if (existing.filePath == raw.filePath ||
                    (!raw.idHash.empty() && existing.idHash == raw.idHash)) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                continue;
            }
            cleanTracks.push_back(sanitizeLocalTrack(raw));
            if (cleanTracks.size() >= kMaxRecentLocalTracks) {
                break;
            }
        }
        profile.recentLocalTracks = std::move(cleanTracks);
    }
}

void SaveManager::pushRecentYouTubeUrl(PlayerProfile& profile, const std::string& url) {
    if (url.empty()) {
        return;
    }
    auto it = std::remove(profile.recentYouTubeUrls.begin(), profile.recentYouTubeUrls.end(), url);
    profile.recentYouTubeUrls.erase(it, profile.recentYouTubeUrls.end());
    profile.recentYouTubeUrls.insert(profile.recentYouTubeUrls.begin(), url);
    if (profile.recentYouTubeUrls.size() > kMaxRecentYouTubeUrls) {
        profile.recentYouTubeUrls.resize(kMaxRecentYouTubeUrls);
    }
}

void SaveManager::pushRecentLocalTrack(PlayerProfile& profile, const RecentLocalTrack& track) {
    if (track.filePath.empty()) {
        return;
    }
    auto it = std::remove_if(profile.recentLocalTracks.begin(),
                             profile.recentLocalTracks.end(),
                             [&track](const RecentLocalTrack& existing) {
                                 return existing.filePath == track.filePath ||
                                        (!track.idHash.empty() && existing.idHash == track.idHash);
                             });
    profile.recentLocalTracks.erase(it, profile.recentLocalTracks.end());
    profile.recentLocalTracks.insert(profile.recentLocalTracks.begin(), sanitizeLocalTrack(track));
    if (profile.recentLocalTracks.size() > kMaxRecentLocalTracks) {
        profile.recentLocalTracks.resize(kMaxRecentLocalTracks);
    }
}

void SaveManager::pushRecentTrackHash(PlayerProfile& profile, const std::string& trackHash) {
    if (trackHash.empty()) {
        return;
    }
    profile.recentTrackHashes.insert(profile.recentTrackHashes.begin(), trackHash);
    if (profile.recentTrackHashes.size() > kMaxRecentTrackHashes) {
        profile.recentTrackHashes.resize(kMaxRecentTrackHashes);
    }
}

}  // namespace neon
