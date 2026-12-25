#include "as6/Engine.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <functional>
#include <iostream>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace as6 {
namespace {

using json = nlohmann::json;

std::string readFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open resource " + path.string());
    std::ostringstream output;
    output << input.rdbuf();
    return output.str();
}

std::vector<std::string> stringArray(const json& value) {
    if (value.is_null()) return {};
    if (value.is_string()) {
        const auto text = value.get<std::string>();
        return text.empty() ? std::vector<std::string>{} : std::vector<std::string>{text};
    }
    if (value.is_array()) return value.get<std::vector<std::string>>();
    return {};
}

std::uint64_t positionKey(int x, int y, int z) {
    const auto ux = static_cast<std::uint32_t>(x);
    const auto uy = static_cast<std::uint32_t>(y);
    const auto uz = static_cast<std::uint32_t>(z);
    return (static_cast<std::uint64_t>(ux) << 42) ^ (static_cast<std::uint64_t>(uy) << 21) ^ uz;
}

std::uint64_t columnKey(int x, int z) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) |
           static_cast<std::uint32_t>(z);
}

bool isAirId(const std::string& id) {
    const auto normalized = normalizeId(id);
    return normalized == "air" || normalized == "cave_air" || normalized == "void_air";
}

} // namespace

Engine::Engine(std::filesystem::path resourceRoot, AudioBackend& audio, RuntimeConfig config)
    : resourceRoot_(std::move(resourceRoot)), audio_(audio), config_(config), random_(0xA56C0DEULL) {}

Engine::~Engine() { stopAllSounds(); }

bool Engine::load() {
    loadEngineSettings(readFile(resourceRoot_ / "basic" / "engine.json"));
    loadBlockGroups();
    loadSoundRegistry();
    loadSoundCollections();
    loadCategories();
    loadFeatures();
    loadGeneralRegions();
    loadDimensions();
    resolveReferences();
    return true;
}

void Engine::loadEngineSettings(const std::string& text) {
    const auto object = json::parse(text);
    settings_.environmentTickTime = object.value("environment-tick-time", settings_.environmentTickTime);
    settings_.soundTickTime = object.value("sound-tick-time", settings_.soundTickTime);
    settings_.averageHeightScanDistance = object.value("average-height-scan-distance", settings_.averageHeightScanDistance);
    settings_.averageHeightScanCount = object.value("average-height-scan-count", settings_.averageHeightScanCount);
    settings_.biomeScanDistance = object.value("biome-scan-distance", settings_.biomeScanDistance);
    settings_.biomeScanCount = object.value("biome-scan-count", settings_.biomeScanCount);
    settings_.airPocketCount = object.value("air-pocket-count", settings_.airPocketCount);
    settings_.airDistance = object.value("air-distance", settings_.airDistance);
    settings_.airSkyDistance = object.value("air-sky-distance", settings_.airSkyDistance);
    settings_.airSkyWeight = object.value("air-sky-weight", settings_.airSkyWeight);
    settings_.airMin = object.value("air-min", settings_.airMin);
    settings_.airMax = object.value("air-max", settings_.airMax);
    settings_.skyDistance = object.value("sky-distance", static_cast<int>(settings_.skyDistance));
    settings_.skyMinCount = object.value("sky-min-count", settings_.skyMinCount);
    settings_.skyMaxCount = object.value("sky-max-count", settings_.skyMaxCount);
    settings_.solids = object.value("solids", settings_.solids);
    settings_.water = object.value("water", settings_.water);
    settings_.biomeTypes = object.value("biome-types", settings_.biomeTypes);
    settings_.defaultBiomeType = object.value("default-biome-type", settings_.defaultBiomeType);
    if (object.contains("fade-volume")) settings_.fadeVolume = object["fade-volume"].is_string() ? std::stod(object["fade-volume"].get<std::string>()) : object["fade-volume"].get<double>();
    if (object.contains("fade-pitch")) settings_.fadePitch = object["fade-pitch"].is_string() ? std::stod(object["fade-pitch"].get<std::string>()) : object["fade-pitch"].get<double>();
    if (object.contains("air-pocket-groups")) {
        settings_.airPocketGroups.clear();
        for (const auto& group : object["air-pocket-groups"]) {
            settings_.airPocketGroups.emplace_back(group.value("distance", 0), group.value("weight", 0.0));
        }
    }
    considerSolid_.name = "consider-solid";
    considerSolid_.patterns = settings_.solids;
    considerWater_.name = "consider-water";
    considerWater_.patterns = settings_.water;
}

void Engine::loadBlockGroups() {
    const auto directory = resourceRoot_ / "basic" / "blockgroups";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        const auto name = entry.path().stem().string();
        const auto array = json::parse(readFile(entry.path()));
        BlockGroup group;
        group.name = name;
        group.patterns = array.get<std::vector<std::string>>();
        blockGroupIndices_[name] = blockGroups_.size();
        blockGroups_.push_back(std::move(group));
    }
}

void Engine::loadSoundRegistry() {
    const auto object = json::parse(readFile(resourceRoot_ / "sounds.json"));
    for (const auto& item : object.items()) {
        if (!item.value().contains("sounds") || !item.value()["sounds"].is_array() ||
            item.value()["sounds"].empty()) continue;
        const auto& sound = item.value()["sounds"][0];
        if (!sound.contains("name") || !sound["name"].is_string()) continue;
        std::string name = sound["name"].get<std::string>();
        const auto colon = name.find(':');
        if (colon != std::string::npos) name.erase(0, colon + 1);
        if (name.find("..") != std::string::npos) continue;
        soundRegistry_[item.key()] = SoundRegistryEntry{"sounds/" + name + ".ogg"};
    }
}

std::string Engine::resolveSoundPath(const std::string& resourceName) const {
    if (resourceName.find("..") != std::string::npos) return {};
    const auto colon = resourceName.find(':');
    if (colon == std::string::npos) return {};
    const auto namespaceName = resourceName.substr(0, colon);
    const auto key = resourceName.substr(colon + 1);
    if (namespaceName != "ambientsounds") return {};
    if (const auto it = soundRegistry_.find(key); it != soundRegistry_.end()) return it->second.relativePath;
    if (key.find('/') != std::string::npos) return "sounds/" + key + ".ogg";
    return {};
}

std::string Engine::resolveEventPath(const std::string& eventName) const {
    return resolveSoundPath(eventName);
}

std::map<std::string, std::string> Engine::soundPathRegistry() const {
    std::map<std::string, std::string> result;
    for (const auto& [key, entry] : soundRegistry_) result.emplace(key, entry.relativePath);
    return result;
}



void Engine::loadSoundCollections() {
    const auto directory = resourceRoot_ / "basic" / "sound_collections";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        const auto collectionName = entry.path().stem().string();
        const auto object = json::parse(readFile(entry.path()));
        std::vector<Sound> sounds;
        if (object.contains("sounds")) {
            for (const auto& item : object["sounds"]) {
                Sound sound;
                sound.name = collectionName + "." + item.value("name", std::string{});
                sound.fullName = sound.name;
                sound.eventFiles = item.value("files", std::vector<std::string>{});
                sound.categories = stringArray(item.contains("category") ? item["category"] : json());
                sound.condition = Condition::parse(item.dump(), collectionName + "/" + sound.name);
                sound.properties = sound.condition->properties;
                for (const auto& event : sound.eventFiles) {
                    if (auto path = resolveSoundPath(event); !path.empty()) sound.filePaths.push_back(path);
                }
                sounds.push_back(std::move(sound));
            }
        }
        soundCollections_[collectionName] = std::move(sounds);
    }
}

void Engine::loadCategories() {
    const auto directory = resourceRoot_ / "basic" / "sound_categories";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        const auto name = entry.path().stem().string();
        const auto object = json::parse(readFile(entry.path()));
        Category category;
        category.name = name;
        category.parent = object.value("parent", std::string{});
        category.condition = Condition::parse(object.dump(), name);
        categories_[name] = std::move(category);
    }
}

std::shared_ptr<FeatureSelection> parseFeatureSelection(const json& object) {
    auto result = std::make_shared<FeatureSelection>();
    result->groups = stringArray(object.contains("groups") ? object["groups"] : json());
    if (object.contains("low-weight") && object["low-weight"].is_number()) result->lowWeight = object["low-weight"].get<double>();
    if (object.contains("high-weight") && object["high-weight"].is_number()) result->highWeight = object["high-weight"].get<double>();
    if (object.contains("low-count") && object["low-count"].is_number()) result->lowCount = object["low-count"].get<double>();
    if (object.contains("high-count") && object["high-count"].is_number()) result->highCount = object["high-count"].get<double>();
    if (object.contains("and")) for (const auto& item : object["and"]) result->andConditions.push_back(parseFeatureSelection(item));
    if (object.contains("or")) for (const auto& item : object["or"]) result->orConditions.push_back(parseFeatureSelection(item));
    if (object.contains("not")) for (const auto& item : object["not"]) result->notConditions.push_back(parseFeatureSelection(item));
    return result;
}

void Engine::loadFeatures() {
    const auto directory = resourceRoot_ / "basic" / "features";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        const auto name = entry.path().stem().string();
        const auto object = json::parse(readFile(entry.path()));
        Feature feature;
        feature.name = name;
        feature.selection = *parseFeatureSelection(object);
        features_[name] = std::move(feature);
    }
}

namespace {
std::string resolveEventPath(const std::string& eventName, const std::map<std::string, std::string>& registry) {
    const auto colon = eventName.find(':');
    if (colon == std::string::npos || eventName.compare(0, colon, "ambientsounds") != 0) return {};
    const auto key = eventName.substr(colon + 1);
    if (const auto it = registry.find(key); it != registry.end()) return it->second;
    if (key.find('/') != std::string::npos) return "sounds/" + key + ".ogg";
    return {};
}
std::vector<Sound> parseSounds(const json& object, const std::string& ownerName,
                               const std::map<std::string, std::string>& registry) {
    std::vector<Sound> sounds;
    if (!object.contains("sounds")) return sounds;
    for (const auto& item : object["sounds"]) {
        Sound sound;
        sound.name = item.value("name", std::string{});
        sound.fullName = ownerName + "." + sound.name;
        sound.eventFiles = item.value("files", std::vector<std::string>{});
        sound.categories = stringArray(item.contains("category") ? item["category"] : json());
        sound.condition = Condition::parse(item.dump(), ownerName + "/" + sound.name);
        sound.properties = sound.condition->properties;
        for (const auto& event : sound.eventFiles) {
            if (auto path = resolveEventPath(event, registry); !path.empty()) sound.filePaths.push_back(path);
        }
        sounds.push_back(std::move(sound));
    }
    return sounds;
}
} // namespace

void Engine::loadGeneralRegions() {
    const auto directory = resourceRoot_ / "basic" / "regions";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        const auto name = entry.path().stem().string();
        const auto object = json::parse(readFile(entry.path()));
        Region region;
        region.name = name;
        region.condition = Condition::parse(object.dump(), name);
        region.sounds = parseSounds(object, name, soundPathRegistry());
        if (object.contains("sound-collections")) {
            for (const auto& collectionName : object["sound-collections"].get<std::vector<std::string>>()) {
                if (const auto it = soundCollections_.find(collectionName); it != soundCollections_.end()) {
                    region.sounds.insert(region.sounds.end(), it->second.begin(), it->second.end());
                }
            }
        }
        generalRegions_[name] = std::move(region);
    }
}

void Engine::loadDimensions() {
    const auto directory = resourceRoot_ / "basic" / "dimensions";
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        const auto object = json::parse(readFile(entry.path()));
        Dimension dimension;
        dimension.name = object.value("name", entry.path().stem().string());
        dimension.dimensionNames = object.value("dimension-names", std::vector<std::string>{});
        dimension.badDimensionNames = object.value("bad-dimension-names", std::vector<std::string>{});
        dimension.mute = object.value("disable-all", false);
        if (object.contains("night") && object["night"].is_boolean()) dimension.night = object["night"].get<bool>();
        if (object.contains("rain") && object["rain"].is_boolean()) dimension.rain = object["rain"].get<bool>();
        if (object.contains("storm") && object["storm"].is_boolean()) dimension.storm = object["storm"].get<bool>();
        if (object.contains("average-height") && object["average-height"].is_number_integer()) {
            dimension.averageHeight = object["average-height"].get<int>();
        }
        if (object.contains("biome-selector")) dimension.biomeSelector = Condition::parse(object["biome-selector"].dump(), dimension.name);
        for (const auto& biomeType : settings_.biomeTypes) {
            const std::string key = biomeType + "-selector";
            if (object.contains(key)) {
                dimension.biomeTypeSelectors[biomeType] = Condition::parse(object[key].dump(), dimension.name + "/" + key);
            }
        }
        if (object.contains("regions")) {
            for (const auto& item : object["regions"]) {
                Region region;
                region.name = item.value("name", std::string{});
                region.condition = Condition::parse(item.dump(), dimension.name + "/" + region.name);
                region.sounds = parseSounds(item, dimension.name + "." + region.name, soundPathRegistry());
                if (item.contains("sound-collections")) {
                    for (const auto& collectionName : item["sound-collections"].get<std::vector<std::string>>()) {
                        if (const auto it = soundCollections_.find(collectionName); it != soundCollections_.end()) {
                            region.sounds.insert(region.sounds.end(), it->second.begin(), it->second.end());
                        }
                    }
                }
                dimension.regions.push_back(std::move(region));
            }
        }
        dimensions_.push_back(std::move(dimension));
    }
}

void Engine::resolveReferences() {
    for (auto& [name, category] : categories_) {
        if (category.parent.empty()) continue;
        if (const auto it = categories_.find(category.parent); it != categories_.end()) {
            category.parentIndex = it->second.parentIndex; // Replaced by the map-order independent index below.
        }
    }
    // nlohmann's ordered map keeps category insertion deterministic, but parent links are resolved
    // after all categories exist to support forward references.
    std::map<std::string, std::size_t> indices;
    std::size_t index = 0;
    for (const auto& [name, category] : categories_) indices[name] = index++;
    for (auto& [name, category] : categories_) {
        if (category.parent.empty()) continue;
        if (const auto it = indices.find(category.parent); it != indices.end()) {
            category.parentIndex = it->second;
            categories_[category.parent].children.push_back(indices[name]);
        }
    }
    sortedCategories_.clear();
    std::unordered_set<std::string> visited;
    std::function<void(const std::string&)> visit = [&](const std::string& name) {
        if (!visited.insert(name).second) return;
        const auto& category = categories_.at(name);
        if (!category.parent.empty()) visit(category.parent);
        sortedCategories_.push_back(indices.at(name));
    };
    for (const auto& [name, category] : categories_) visit(name);

    auto validateSounds = [&](Region& region) {
        for (auto& sound : region.sounds) {
            if (sound.filePaths.empty()) {
                throw std::runtime_error("Sound " + sound.fullName + " has no resolvable files");
            }
            for (const auto& path : sound.filePaths) {
                if (!std::filesystem::exists(resourceRoot_ / path)) {
                    throw std::runtime_error("Missing sound resource " + path + " for " + sound.fullName);
                }
            }
        }
    };
    for (auto& [name, region] : generalRegions_) validateSounds(region);
    for (auto& dimension : dimensions_) for (auto& region : dimension.regions) validateSounds(region);
}

void Engine::reset() {
    stopAllSounds();
    tick_ = 0;
    currentDimension_ = nullptr;
    environment_ = {};
    for (auto& [name, category] : categories_) category.selection.reset();
    for (auto& [name, region] : generalRegions_) {
        region.active = false;
        region.selection.reset();
    }
    for (auto& dimension : dimensions_) {
        for (auto& region : dimension.regions) {
            region.active = false;
            region.selection.reset();
        }
    }
}

Region* Engine::findRegion(const std::string& name) {
    if (currentDimension_) {
        for (auto& region : currentDimension_->regions) {
            if (region.name == name) return const_cast<Region*>(&region);
        }
    }
    if (const auto it = generalRegions_.find(name); it != generalRegions_.end()) return &it->second;
    return nullptr;
}

const Region* Engine::findRegion(const std::string& name) const {
    if (currentDimension_) {
        for (const auto& region : currentDimension_->regions) {
            if (region.name == name) return &region;
        }
    }
    if (const auto it = generalRegions_.find(name); it != generalRegions_.end()) return &it->second;
    return nullptr;
}

std::optional<Selection> Engine::regionValue(const std::string& name, int depth) {
    auto* region = findRegion(name);
    if (!region || !region->condition) return std::nullopt;
    auto selection = region->condition->value(environment_, *this, depth + 1);
    if (selection) selection->mulSetting(region->volumeSetting);
    return selection;
}

void Engine::update(World& world, Vec3 playerPosition, float eyeY) {
    if (!config_.enabled) {
        if (activeSoundCount() != 0) reset();
        return;
    }
    if (tick_ == 0) reset();
    analyzeFast(world, playerPosition, eyeY);
    audio_.setPosition(static_cast<float>(playerPosition.x), static_cast<float>(playerPosition.y),
                       static_cast<float>(playerPosition.z));
    selectDimensionAndBiomes();
    if (tick_ % static_cast<std::uint64_t>(std::max(1, settings_.environmentTickTime)) == 0) {
        analyzeTerrain(world);
        analyzeBiomes(world, playerPosition);
    }
    if (tick_ % static_cast<std::uint64_t>(std::max(1, settings_.soundTickTime)) == 0) {
        updateCategories();
        updateRegions();
    }
    fastTick();
    ++tick_;
}

void Engine::analyzeFast(World& world, Vec3 playerPosition, float eyeY) {
    environment_.playerPosition = playerPosition;
    environment_.playerEyeY = eyeY;
    environment_.dimensionId = world.dimensionId();
    const int time = std::clamp(world.timeOfDay(), 0, 23999);
    environment_.dayTimeHour = std::fmod(time / 1000.0 + 6.0, 24.0);
    environment_.sunAngle = time / 24000.0 * 360.0;
    environment_.night = environment_.dayTimeHour < 6.0 || environment_.dayTimeHour >= 18.0;
    const int px = static_cast<int>(std::floor(playerPosition.x));
    const int py = static_cast<int>(std::floor(playerPosition.y));
    const int pz = static_cast<int>(std::floor(playerPosition.z));
    environment_.raining = world.rainingAt(px, py + 1, pz);
    environment_.temperature = world.biomeTemperature(px, py, pz);
    environment_.snowing = world.raining() && environment_.temperature <= 0.0;
    environment_.thundering = world.thundering() && !environment_.snowing;
    environment_.absoluteHeight = eyeY;
    environment_.relativeHeight = eyeY - environment_.averageHeight;
    environment_.relativeMinHeight = eyeY - environment_.maxHeight;
    environment_.relativeMaxHeight = eyeY - environment_.minHeight;
    environment_.underwater = 0.0;
    if (world.block(px, static_cast<int>(std::floor(eyeY)), pz).water) {
        for (int y = static_cast<int>(std::floor(eyeY)); y < static_cast<int>(std::floor(eyeY)) + 64; ++y) {
            if (!world.block(px, y, pz).water) break;
            ++environment_.underwater;
        }
    }
    if (tick_ % 4 == 0) environment_.entities = world.nearbyEntities(playerPosition);
}

void Engine::selectDimensionAndBiomes() {
    // The bridge maps Bedrock's numeric dimension to the Java-compatible names used by assets.
    if (environment_.dimensionId.empty()) environment_.dimensionId = "minecraft:overworld";
    currentDimension_ = nullptr;
    for (auto& dimension : dimensions_) {
        bool matches = false;
        if (!dimension.dimensionNames.empty()) {
            for (const auto& name : dimension.dimensionNames) {
                if (wildcardMatch(environment_.dimensionId, name)) { matches = true; break; }
            }
        } else {
            matches = true;
        }
        for (const auto& bad : dimension.badDimensionNames) {
            if (wildcardMatch(environment_.dimensionId, bad)) matches = false;
        }
        if (matches) { currentDimension_ = &dimension; break; }
    }
    environment_.muted = currentDimension_ ? currentDimension_->mute : true;
    if (currentDimension_) {
        if (currentDimension_->night) environment_.night = *currentDimension_->night;
        if (currentDimension_->rain) environment_.raining = *currentDimension_->rain;
        if (currentDimension_->storm) environment_.thundering = *currentDimension_->storm;
        if (currentDimension_->averageHeight) {
            environment_.averageHeight = environment_.minHeight = environment_.maxHeight = *currentDimension_->averageHeight;
        }
        environment_.biomeVolume = 1.0;
        for (const auto& type : settings_.biomeTypes) environment_.biomeTypeVolumes[type] = 1.0;
        if (currentDimension_->biomeSelector) {
            auto selection = currentDimension_->biomeSelector->value(environment_, *this);
            environment_.biomeVolume = selection ? selection->volume() : 0.0;
        }
        std::unordered_set<std::string> selectedTypes;
        for (const auto& [type, selector] : currentDimension_->biomeTypeSelectors) {
            auto selection = selector->value(environment_, *this);
            environment_.biomeTypeVolumes[type] = selection ? selection->volume() : 0.0;
            selectedTypes.insert(type);
        }
        // Biome types without an explicit selector (notably "underground") default
        // to 1.0, which made cave ambience play on the surface. Derive them from
        // sky access so "underground" only activates when the player is sheltered
        // and "surface" fades out underground.
        const double sky = std::clamp(environment_.airPocket.sky, 0.0, 1.0);
        for (const auto& type : settings_.biomeTypes) {
            if (selectedTypes.count(type)) continue;
            if (type == "underground") environment_.biomeTypeVolumes[type] = 1.0 - sky;
            else if (type == "surface") environment_.biomeTypeVolumes[type] = sky;
        }
    } else {
        environment_.biomeVolume = 0.0;
        for (const auto& type : settings_.biomeTypes) environment_.biomeTypeVolumes[type] = 0.0;
    }
}

void Engine::analyzeBiomes(World& world, Vec3 playerPosition) {
    environment_.biomes.clear();
    environment_.rainSurfaceVolume = 0.0;
    if (environment_.biomeVolume <= 0.0) return;
    const int px = static_cast<int>(std::floor(playerPosition.x));
    const int py = static_cast<int>(std::floor(playerPosition.y));
    const int pz = static_cast<int>(std::floor(playerPosition.z));
    const double squaredDistance = std::pow(settings_.biomeScanCount * settings_.biomeScanDistance * 2, 2);
    std::unordered_map<std::string, double> best;
    for (int x = -settings_.biomeScanCount; x <= settings_.biomeScanCount; ++x) {
        for (int z = -settings_.biomeScanCount; z <= settings_.biomeScanCount; ++z) {
            const int sx = px + x * settings_.biomeScanDistance;
            const int sz = pz + z * settings_.biomeScanDistance;
            const double dx = sx - px;
            const double dz = sz - pz;
            const double distance = dx * dx + dz * dz;
            const double weight = std::max(0.0, (1.0 - distance / std::max(1.0, squaredDistance)) * environment_.biomeVolume);
            const std::string id = world.biome(sx, py, sz);
            best[id] = std::max(best[id], weight);
            if (world.raining() && world.rainingAt(sx, py, sz)) {
                const double temperature = world.biomeTemperature(sx, py, sz);
                if (temperature > 0.0) environment_.rainSurfaceVolume = std::max(environment_.rainSurfaceVolume, weight);
            }
        }
    }
    for (const auto& [id, weight] : best) {
        BiomeSample sample;
        sample.id = id;
        sample.weight = weight;
        sample.temperature = world.biomeTemperature(px, py, pz);
        environment_.biomes.push_back(sample);
    }
}

bool Engine::matchesBiome(const std::string& biome, const std::vector<std::string>& patterns) const {
    const auto normalized = normalizeId(biome);
    for (auto pattern : patterns) {
        const bool tag = pattern.rfind('#', 0) == 0;
        if (tag) pattern.erase(0, 1);
        pattern = normalizeId(pattern);
        if (wildcardMatch(normalized, pattern)) return true;
        if (!tag) continue;
        const auto has = [&](std::initializer_list<const char*> words) {
            for (const auto* word : words) if (normalized.find(word) != std::string::npos) return true;
            return false;
        };
        if (pattern == "is_forest" && has({"forest", "wood", "birch", "jungle", "swamp", "mangrove", "taiga"})) return true;
        if (pattern == "is_mountain" && has({"mountain", "hill", "peak", "extreme"})) return true;
        if (pattern == "is_river" && normalized.find("river") != std::string::npos) return true;
        if (pattern == "is_ocean" && normalized.find("ocean") != std::string::npos) return true;
        if (pattern == "is_beach" && normalized.find("beach") != std::string::npos) return true;
        if (pattern == "is_snowy" && has({"snow", "ice", "frozen", "cold"})) return true;
        if (pattern == "is_desert" && has({"desert", "mesa", "badlands"})) return true;
        if (pattern == "is_jungle" && normalized.find("jungle") != std::string::npos) return true;
        if (pattern == "is_taiga" && normalized.find("taiga") != std::string::npos) return true;
        if (pattern == "is_swamp" && normalized.find("swamp") != std::string::npos) return true;
        if (pattern == "is_nether" && has({"nether", "wasteland", "soul", "warped", "crimson", "basalt"})) return true;
        if (pattern == "is_end" && normalized.find("end") != std::string::npos) return true;
        if (pattern == "is_cave" && has({"cave", "deep_dark", "underground"})) return true;
        if (pattern == "is_plains" && has({"plains", "meadow"})) return true;
    }
    return false;
}

bool Engine::matchesBlockGroup(const BlockGroup& group, const std::string& blockId) const {
    const auto normalized = normalizeId(blockId);
    const auto full = [&] {
        std::string value = blockId;
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return value;
    }();
    for (auto pattern : group.patterns) {
        std::transform(pattern.begin(), pattern.end(), pattern.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (pattern.rfind('&', 0) == 0) {
            pattern.erase(0, 1);
            if (normalized.size() >= pattern.size() && normalized.compare(normalized.size() - pattern.size(), pattern.size(), pattern) == 0) return true;
            continue;
        }
        if (pattern.rfind('#', 0) == 0) {
            pattern.erase(0, 1);
            const auto tag = normalizeId(pattern);
            if (tag == "base_stone_overworld" &&
                (normalized == "stone" || (normalized.size() >= 5 && normalized.compare(normalized.size() - 5, 5, "stone") == 0) || normalized == "tuff" ||
                 normalized == "calcite" || normalized == "dirt" || normalized == "granite" ||
                 normalized == "diorite" || normalized == "andesite" || normalized == "deepslate")) return true;
            if (tag == "doors" && normalized.size() >= 5 && normalized.compare(normalized.size() - 5, 5, "_door") == 0) return true;
            if (tag == "stairs" && normalized.size() >= 7 && normalized.compare(normalized.size() - 7, 7, "_stairs") == 0) return true;
            if (tag == "slabs" && normalized.size() >= 5 && normalized.compare(normalized.size() - 5, 5, "_slab") == 0) return true;
            if (tag == "trapdoors" && normalized.size() >= 9 && normalized.compare(normalized.size() - 9, 9, "_trapdoor") == 0) return true;
            if (tag == "glass_panes" && ((normalized.size() >= 5 && normalized.compare(normalized.size() - 5, 5, "_pane") == 0) || normalized == "glass")) return true;
            if (tag == "grass" && (normalized.find("grass") != std::string::npos || normalized.find("fern") != std::string::npos)) return true;
            if (tag == "impermeable" && normalized != "water" && !(normalized.size() >= 3 && normalized.compare(normalized.size() - 3, 3, "air") == 0)) return true;
            continue;
        }
        if (wildcardMatch(normalized, normalizeId(pattern)) || wildcardMatch(full, pattern)) return true;
    }
    return false;
}

bool Engine::isSolidForScan(const BlockSample& block) const {
    if (isAirId(block.id) || block.water) return false;
    return block.solid || matchesBlockGroup(considerSolid_, block.id);
}

double Engine::airWeightFactor(int distance) const {
    int cumulative = 0;
    for (const auto& [range, weight] : settings_.airPocketGroups) {
        cumulative += range;
        if (distance < cumulative) return weight;
    }
    return 0.0;
}

void Engine::analyzeTerrain(World& world) {
    if (currentDimension_ && currentDimension_->averageHeight) {
        environment_.averageHeight = environment_.minHeight = environment_.maxHeight = *currentDimension_->averageHeight;
    } else {
        int sum = 0;
        int count = 0;
        int minimum = 320;
        int maximum = -64;
        const int scanCount = std::min(3, settings_.averageHeightScanCount);
        const int baseX = static_cast<int>(std::floor(environment_.playerPosition.x));
        const int baseZ = static_cast<int>(std::floor(environment_.playerPosition.z));
        for (int x = -scanCount; x <= scanCount; ++x) {
            for (int z = -scanCount; z <= scanCount; ++z) {
                int height = -64;
                for (int y = 320; y >= -64; --y) {
                    const auto block = world.block(baseX + x * settings_.averageHeightScanDistance,
                                                   y, baseZ + z * settings_.averageHeightScanDistance);
                    if (block.solid || block.water || block.leaves) { height = y; break; }
                }
                sum += height;
                ++count;
                minimum = std::min(minimum, height);
                maximum = std::max(maximum, height);
            }
        }
        if (count != 0) {
            environment_.averageHeight = static_cast<double>(sum) / count;
            environment_.minHeight = minimum;
            environment_.maxHeight = maximum;
        }
    }

    struct Node { int x, y, z, distance; };
    std::queue<Node> queue;
    std::unordered_set<std::uint64_t> visited;
    const int originX = static_cast<int>(std::floor(environment_.playerPosition.x));
    const int originY = static_cast<int>(std::floor(environment_.playerEyeY));
    const int originZ = static_cast<int>(std::floor(environment_.playerPosition.z));
    queue.push({originX, originY, originZ, 0});
    visited.insert(positionKey(originX, originY, originZ));
    std::map<std::string, double> blockCounts;
    std::unordered_set<std::uint64_t> skyTested;
    double distributionCounter = 0.0;
    int openCount = 0;
    int solidCount = 0;
    int skyColumns = 0;
    int shelteredColumns = 0;
    double lightSum = 0.0;
    int lightCount = 0;
    const int maxPositions = std::max(1, std::min(config_.scanStepAmount, settings_.airPocketCount));
    while (!queue.empty() && static_cast<int>(visited.size()) < maxPositions) {
        Node node = queue.front();
        queue.pop();
        const auto block = world.block(node.x, node.y, node.z);
        const bool open = isAirId(block.id) || !isSolidForScan(block);
        const double weight = airWeightFactor(node.distance);
        if (open) {
            ++openCount;
            if (!isAirId(block.id)) {
                blockCounts[block.id] += weight;
                distributionCounter += weight;
            }
            const auto column = columnKey(node.x, node.z);
            if (skyTested.insert(column).second) {
                bool canSeeSky = true;
                for (int y = node.y + 1; y <= node.y + static_cast<int>(settings_.skyDistance); ++y) {
                    if (isSolidForScan(world.block(node.x, y, node.z))) { canSeeSky = false; break; }
                }
                if (canSeeSky) ++skyColumns;
                else ++shelteredColumns;
            }
            constexpr int dx[] = {1, -1, 0, 0, 0, 0};
            constexpr int dy[] = {0, 0, 1, -1, 0, 0};
            constexpr int dz[] = {0, 0, 0, 0, 1, -1};
            for (int i = 0; i < 6 && static_cast<int>(visited.size()) < maxPositions; ++i) {
                const int nx = node.x + dx[i];
                const int ny = node.y + dy[i];
                const int nz = node.z + dz[i];
                const auto key = positionKey(nx, ny, nz);
                if (!visited.insert(key).second) continue;
                queue.push({nx, ny, nz, node.distance + 1});
            }
        } else {
            ++solidCount;
            blockCounts[block.id] += weight;
            distributionCounter += weight;
            const int light = std::clamp(world.light(node.x, node.y, node.z), 0, 15);
            lightSum += light;
            ++lightCount;
        }
    }
    std::map<std::string, BlockDistribution> distribution;
    for (const auto& group : blockGroups_) {
        BlockDistribution value;
        for (const auto& [id, count] : blockCounts) {
            if (matchesBlockGroup(group, id)) value.count += count;
        }
        value.percentage = distributionCounter > 0.0 ? value.count / distributionCounter : 0.0;
        distribution[group.name] = value;
    }
    AirPocket pocket;
    pocket.averageLight = lightCount ? lightSum / lightCount / 15.0 : 1.0;
    pocket.averageBlockLight = pocket.averageLight;
    pocket.averageSkyLight = skyColumns > shelteredColumns ? 1.0 : pocket.averageLight;
    pocket.air = std::clamp(static_cast<double>(openCount) / std::max(1.0, openCount + solidCount * 4.0), 0.0, 1.0);
    pocket.sky = std::clamp(static_cast<double>(skyColumns) / std::max(1, skyColumns + shelteredColumns), 0.0, 1.0);
    for (const auto& [name, feature] : features_) {
        const double value = feature.selection.volume(distribution);
        if (value > 0.0) pocket.features[name] = value;
    }
    environment_.airPocket = std::move(pocket);
}

void Engine::updateCategories() {
    for (const auto index : sortedCategories_) {
        auto it = std::next(categories_.begin(), static_cast<std::ptrdiff_t>(index));
        auto& category = it->second;
        auto selection = category.condition->value(environment_, *this);
        if (selection) {
            selection->mulSetting(category.volumeSetting);
            if (category.parentIndex != static_cast<std::size_t>(-1)) {
                auto parentIt = std::next(categories_.begin(), static_cast<std::ptrdiff_t>(category.parentIndex));
                if (parentIt->second.selection) {
                    selection->mulVolume(*parentIt->second.selection);
                    SoundProperties properties = parentIt->second.selection->properties;
                    // Category conditions override their parent, matching the Java property overlay.
                    auto overlay = properties;
                    auto apply = [](SoundProperties& target, const SoundProperties& source) {
                        auto set = [](auto& dst, const auto& src) { if (src.has_value()) dst = src; };
                        set(target.transition, source.transition);
                        target.pitch = source.pitch;
                        set(target.fadeVolume, source.fadeVolume);
                        set(target.fadeInVolume, source.fadeInVolume);
                        set(target.fadeOutVolume, source.fadeOutVolume);
                        set(target.fadePitch, source.fadePitch);
                        set(target.fadeInPitch, source.fadeInPitch);
                        set(target.fadeOutPitch, source.fadeOutPitch);
                        set(target.mute, source.mute);
                        set(target.mutePriority, source.mutePriority);
                        target.randomOffset = source.randomOffset;
                    };
                    apply(overlay, selection->properties);
                    selection->properties = overlay;
                }
            }
        }
        category.selection = std::move(selection);
    }
}

void Engine::updateRegions() {
    auto updateOne = [&](Region& region) {
        auto selection = region.condition->value(environment_, *this);
        if (selection) selection->mulSetting(region.volumeSetting);
        region.selection = selection;
        bool any = false;
        for (auto& sound : region.sounds) {
            updateSoundAim(sound, selection);
            any = any || sound.active;
        }
        region.active = any;
    };
    for (auto& [name, region] : generalRegions_) updateOne(region);
    // Dimension-scoped regions (e.g. the nether's "suspense" ambience) must only
    // evaluate in their own dimension. Iterating every dimension made the nether
    // sound play in the overworld. generalRegions_ still play everywhere.
    if (currentDimension_) for (auto& region : currentDimension_->regions) updateOne(region);
}

void Engine::updateSoundAim(Sound& sound, const std::optional<Selection>& regionSelection) {
    std::optional<Selection> selection;
    if (regionSelection && sound.condition) selection = sound.condition->value(environment_, *this);
    if (!selection) {
        sound.aimedConditionVolume = 0.0;
        sound.aimedOutputVolume = 0.0;
        sound.currentProperties = sound.properties;
        return;
    }
    Selection combined = *regionSelection;
    // Category selections are applied before the sound's own condition, as in AmbientSounds.
    for (const auto& categoryName : sound.categories) {
        if (const auto it = categories_.find(categoryName); it != categories_.end() && it->second.selection) {
            combined.mulVolume(*it->second.selection);
            auto properties = it->second.selection->properties;
            // Overlay in a local helper to avoid depending on implementation details in Condition.
            auto apply = [](SoundProperties& target, const SoundProperties& source) {
                auto set = [](auto& dst, const auto& src) { if (src.has_value()) dst = src; };
                set(target.transition, source.transition);
                target.pitch = source.pitch;
                set(target.fadeVolume, source.fadeVolume);
                set(target.fadeInVolume, source.fadeInVolume);
                set(target.fadeOutVolume, source.fadeOutVolume);
                set(target.fadePitch, source.fadePitch);
                set(target.fadeInPitch, source.fadeInPitch);
                set(target.fadeOutPitch, source.fadeOutPitch);
                set(target.mute, source.mute);
                set(target.mutePriority, source.mutePriority);
                target.randomOffset = source.randomOffset;
            };
            apply(combined.properties, properties);
        }
    }
    combined.mulVolume(*selection);
    // The sound's own properties have the final say.
    auto applySoundProperties = combined.properties;
    auto apply = [](SoundProperties& target, const SoundProperties& source) {
        auto set = [](auto& dst, const auto& src) { if (src.has_value()) dst = src; };
        set(target.transition, source.transition);
        target.pitch = source.pitch;
        set(target.fadeVolume, source.fadeVolume);
        set(target.fadeInVolume, source.fadeInVolume);
        set(target.fadeOutVolume, source.fadeOutVolume);
        set(target.fadePitch, source.fadePitch);
        set(target.fadeInPitch, source.fadeInPitch);
        set(target.fadeOutPitch, source.fadeOutPitch);
        set(target.mute, source.mute);
        set(target.mutePriority, source.mutePriority);
        target.randomOffset = source.randomOffset;
        if (source.pause.min || source.pause.max) target.pause = source.pause;
        if (source.length.min || source.length.max) target.length = source.length;
    };
    apply(applySoundProperties, selection->properties);
    combined.properties = applySoundProperties;
    const double dimensionVolume = currentDimension_ ? currentDimension_->volumeSetting : 0.0;
    sound.aimedConditionVolume = combined.conditionVolume;
    sound.aimedOutputVolume = combined.volume() * sound.volumeSetting * dimensionVolume * config_.volume;
    sound.currentProperties = combined.properties;
    sound.aimedPitch = std::clamp(combined.properties.pitchValue(environment_.underwater), 0.5, 2.0);
    sound.active = sound.active || sound.aimedConditionVolume > 0.0 || sound.aimedOutputVolume > 0.0;
}

void Engine::fastTick() {
    struct Mute { double priority; double amount; };
    std::vector<Mute> mutes;
    auto collect = [&](Region& region) {
        for (auto& sound : region.sounds) {
            if (!sound.hasPrimary || !sound.currentProperties.mute) continue;
            const double amount = *sound.currentProperties.mute * sound.currentConditionVolume;
            if (amount > 0.0) mutes.push_back({sound.currentProperties.mutePriority.value_or(0.0), amount});
        }
    };
    for (auto& [name, region] : generalRegions_) collect(region);
    if (currentDimension_) for (auto& region : currentDimension_->regions) collect(region);
    auto tickRegion = [&](Region& region) {
        for (auto& sound : region.sounds) {
            double mute = 0.0;
            if (sound.currentProperties.mute && sound.hasPrimary) {
                const double priority = sound.currentProperties.mutePriority.value_or(0.0);
                for (const auto& entry : mutes) {
                    if (entry.priority > priority) mute = std::max(mute, entry.amount);
                }
            }
            fastTickSound(sound, std::clamp(1.0 - mute, 0.0, 1.0));
        }
    };
    for (auto& [name, region] : generalRegions_) tickRegion(region);
    if (currentDimension_) for (auto& region : currentDimension_->regions) tickRegion(region);
}

int Engine::randomFile(const Sound& sound, std::optional<int> except) {
    if (sound.filePaths.size() <= 1) return 0;
    if (except && sound.filePaths.size() == 2) return *except == 0 ? 1 : 0;
    std::uniform_int_distribution<std::size_t> distribution(0, sound.filePaths.size() - 1);
    std::size_t index = distribution(random_);
    if (except && index >= static_cast<std::size_t>(*except)) ++index;
    return static_cast<int>(index % sound.filePaths.size());
}

void Engine::startPrimary(Sound& sound) {
    if (sound.filePaths.empty() || sound.hasPrimary) return;
    if (activeSoundCount() >= static_cast<std::size_t>(std::max(1, config_.maxActiveSounds))) return;
    const int index = randomFile(sound);
    const bool hasLength = sound.currentProperties.length.min || sound.currentProperties.length.max;
    const bool hasPause = sound.currentProperties.pause.min || sound.currentProperties.pause.max;
    sound.primaryLoop = hasLength || (!hasPause && sound.filePaths.size() == 1);
    sound.primaryDuration = hasLength ? static_cast<int>(sound.currentProperties.length.randomValue(random_)) : -1;
    sound.primaryTicks = 0;
    sound.primaryIndex = index;
    sound.primaryPitch = sound.aimedPitch;
    const float volume = static_cast<float>(std::clamp(sound.currentOutputVolume, 0.0, 2.0));
    if (volume <= 0.001f) return;
    sound.primaryChannel = audio_.play(sound.filePaths[index], sound.primaryLoop, volume,
                                      static_cast<float>(sound.primaryPitch),
                                      sound.currentProperties.randomOffset && config_.playSoundWithOffset);
    if (sound.primaryChannel != 0) {
        sound.hasPrimary = true;
        sound.pauseTimer = -1;
    }
}

void Engine::startSecondary(Sound& sound, int index) {
    if (sound.hasSecondary || sound.filePaths.empty()) return;
    const bool hasLength = sound.currentProperties.length.min || sound.currentProperties.length.max;
    sound.secondaryLoop = hasLength || sound.filePaths.size() == 1;
    sound.secondaryDuration = hasLength ? static_cast<int>(sound.currentProperties.length.randomValue(random_)) : -1;
    sound.secondaryTicks = 0;
    sound.secondaryIndex = index;
    sound.secondaryPitch = sound.primaryPitch;
    sound.secondaryChannel = audio_.play(sound.filePaths[index], sound.secondaryLoop, 0.0f,
                                        static_cast<float>(sound.secondaryPitch), false);
    if (sound.secondaryChannel != 0) sound.hasSecondary = true;
}

void Engine::stopPrimary(Sound& sound) {
    if (sound.hasPrimary) audio_.stop(sound.primaryChannel);
    sound.primaryChannel = 0;
    sound.hasPrimary = false;
    sound.primaryTicks = 0;
    sound.primaryDuration = -1;
    sound.pauseTimer = -1;
}

void Engine::stopSecondary(Sound& sound) {
    if (sound.hasSecondary) audio_.stop(sound.secondaryChannel);
    sound.secondaryChannel = 0;
    sound.hasSecondary = false;
    sound.secondaryTicks = 0;
    sound.secondaryDuration = -1;
}

void Engine::fastTickSound(Sound& sound, double muteFactor) {
    const auto& properties = sound.currentProperties;
    const double fadeStep = properties.fadeInVolumeValue(settings_.fadeVolume);
    if (sound.currentConditionVolume < sound.aimedConditionVolume) {
        sound.currentConditionVolume += std::min(fadeStep, sound.aimedConditionVolume - sound.currentConditionVolume);
    } else if (sound.currentConditionVolume > sound.aimedConditionVolume) {
        sound.currentConditionVolume -= std::min(properties.fadeOutVolumeValue(settings_.fadeVolume),
                                                 sound.currentConditionVolume - sound.aimedConditionVolume);
    }
    if (sound.currentOutputVolume < sound.aimedOutputVolume) {
        sound.currentOutputVolume += std::min(fadeStep, sound.aimedOutputVolume - sound.currentOutputVolume);
    } else if (sound.currentOutputVolume > sound.aimedOutputVolume) {
        sound.currentOutputVolume -= std::min(properties.fadeOutVolumeValue(settings_.fadeVolume),
                                              sound.currentOutputVolume - sound.aimedOutputVolume);
    }
    const double pitchFade = properties.fadeInPitchValue(settings_.fadePitch);
    if (!sound.hasPrimary) {
        if (sound.pauseTimer == -1 && (properties.pause.min || properties.pause.max)) {
            sound.pauseTimer = static_cast<int>(properties.pause.randomValue(random_));
        }
        if (sound.pauseTimer > 0) --sound.pauseTimer;
        if (sound.pauseTimer <= 0) startPrimary(sound);
    } else {
        ++sound.primaryTicks;
        if (sound.primaryDuration >= 0 && sound.primaryTicks >= sound.primaryDuration) {
            const bool hasPause = properties.pause.min || properties.pause.max;
            if (!hasPause && sound.filePaths.size() > 1 && !sound.hasSecondary) {
                startSecondary(sound, randomFile(sound, sound.primaryIndex));
                sound.transition = 0;
                sound.transitionTime = properties.transition.value_or(60);
            } else {
                stopPrimary(sound);
            }
        } else if (!sound.primaryLoop && !audio_.isPlaying(sound.primaryChannel)) {
            stopPrimary(sound);
        }
        if (sound.hasPrimary) {
            if (sound.primaryPitch < sound.aimedPitch) sound.primaryPitch += std::min(pitchFade, sound.aimedPitch - sound.primaryPitch);
            else sound.primaryPitch -= std::min(pitchFade, sound.primaryPitch - sound.aimedPitch);
            double primaryVolume = sound.currentOutputVolume;
            if (sound.hasSecondary) {
                ++sound.transition;
                const double t = sound.transitionTime > 0 ? std::min(1.0, static_cast<double>(sound.transition) / sound.transitionTime) : 1.0;
                primaryVolume *= 1.0 - t;
                audio_.update(sound.secondaryChannel, static_cast<float>(sound.currentOutputVolume * t * muteFactor),
                              static_cast<float>(sound.secondaryPitch));
                if (t >= 1.0) {
                    audio_.stop(sound.primaryChannel);
                    sound.primaryChannel = sound.secondaryChannel;
                    sound.primaryIndex = sound.secondaryIndex;
                    sound.primaryTicks = 0;
                    sound.primaryDuration = sound.secondaryDuration;
                    sound.primaryLoop = sound.secondaryLoop;
                    sound.primaryPitch = sound.secondaryPitch;
                    sound.hasPrimary = true;
                    sound.hasSecondary = false;
                    sound.secondaryChannel = 0;
                    sound.transition = 0;
                    sound.transitionTime = 0;
                }
            }
            if (sound.hasPrimary) {
                audio_.update(sound.primaryChannel, static_cast<float>(std::clamp(primaryVolume * muteFactor, 0.0, 2.0)),
                              static_cast<float>(std::clamp(sound.primaryPitch, 0.5, 2.0)));
            }
        }
    }
    if (!sound.hasPrimary && !sound.hasSecondary && sound.currentConditionVolume <= 0.001 &&
        sound.currentOutputVolume <= 0.001 && sound.aimedConditionVolume <= 0.001 && sound.aimedOutputVolume <= 0.001) {
        sound.active = false;
        sound.pauseTimer = -1;
    }
}

void Engine::stopAllSounds() {
    auto stopRegion = [&](Region& region) {
        for (auto& sound : region.sounds) {
            if (sound.hasPrimary) audio_.stop(sound.primaryChannel);
            if (sound.hasSecondary) audio_.stop(sound.secondaryChannel);
            Sound fresh;
            fresh.name = sound.name;
            fresh.fullName = sound.fullName;
            fresh.eventFiles = sound.eventFiles;
            fresh.filePaths = sound.filePaths;
            fresh.categories = sound.categories;
            fresh.condition = sound.condition;
            fresh.properties = sound.properties;
            fresh.volumeSetting = sound.volumeSetting;
            sound = std::move(fresh);
        }
        region.active = false;
        region.selection.reset();
    };
    for (auto& [name, region] : generalRegions_) stopRegion(region);
    for (auto& dimension : dimensions_) for (auto& region : dimension.regions) stopRegion(region);
}

std::size_t Engine::activeSoundCount() const {
    std::size_t count = 0;
    auto countRegion = [&](const Region& region) {
        for (const auto& sound : region.sounds) count += sound.hasPrimary ? 1 : 0;
    };
    for (const auto& [name, region] : generalRegions_) countRegion(region);
    for (const auto& dimension : dimensions_) for (const auto& region : dimension.regions) countRegion(region);
    return count;
}

} // namespace as6
