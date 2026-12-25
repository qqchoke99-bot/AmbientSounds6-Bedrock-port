#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace as6 {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct BlockSample {
    std::string id = "minecraft:air";
    bool solid = false;
    bool water = false;
    bool leaves = false;
};

struct EntitySample {
    std::string type = "minecraft:unknown";
    Vec3 position{};
    double distance = 0.0;
};

struct BlockDistribution {
    double count = 0.0;
    double percentage = 0.0;
};

struct AirPocket {
    std::map<std::string, double> features;
    double averageLight = 1.0;
    double averageBlockLight = 1.0;
    double averageSkyLight = 1.0;
    double air = 1.0;
    double sky = 1.0;

    double volume(const std::vector<std::string>& names) const;
};

struct BiomeSample {
    std::string id;
    double weight = 0.0;
    double temperature = 0.5;
};

struct EntityConditionData;

struct Environment {
    std::string dimensionId = "minecraft:overworld";
    Vec3 playerPosition{};
    float playerEyeY = 64.0f;
    bool muted = false;
    bool night = false;
    double sunAngle = 180.0;
    double dayTimeHour = 12.0;
    bool raining = false;
    bool snowing = false;
    bool thundering = false;
    double rainSurfaceVolume = 0.0;
    double biomeVolume = 1.0;
    std::map<std::string, double> biomeTypeVolumes;
    std::vector<BiomeSample> biomes;
    double absoluteHeight = 64.0;
    double relativeHeight = 0.0;
    double relativeMinHeight = 0.0;
    double relativeMaxHeight = 0.0;
    double underwater = 0.0;
    double temperature = 0.5;
    double averageHeight = 64.0;
    double minHeight = 64.0;
    double maxHeight = 64.0;
    AirPocket airPocket;
    std::vector<EntitySample> entities;
};

class World {
public:
    virtual ~World() = default;
    virtual BlockSample block(int x, int y, int z) = 0;
    virtual std::string biome(int x, int y, int z) = 0;
    virtual double biomeTemperature(int x, int y, int z) = 0;
    virtual int light(int x, int y, int z) = 0;
    virtual std::string dimensionId() = 0;
    virtual int timeOfDay() = 0;
    virtual bool raining() = 0;
    virtual bool thundering() = 0;
    virtual bool rainingAt(int x, int y, int z) = 0;
    virtual std::vector<EntitySample> nearbyEntities(Vec3 position) = 0;
};

class AudioBackend {
public:
    virtual ~AudioBackend() = default;
    virtual std::uint64_t play(const std::string& relativePath, bool loop, float volume,
                               float pitch, bool randomOffset) = 0;
    virtual void update(std::uint64_t channel, float volume, float pitch) = 0;
    virtual bool isPlaying(std::uint64_t channel) = 0;
    virtual void stop(std::uint64_t channel) = 0;
    // Optional 3D listener/position update. Backends that only play 2D audio can
    // ignore this; FmodAudio uses it to keep 3D sounds at the player position.
    virtual void setPosition(float x, float y, float z) { (void)x; (void)y; (void)z; }
};

struct RuntimeConfig {
    bool enabled = true;
    double volume = 1.0;
    bool useSoundMasterSource = false;
    int scanStepAmount = 10000;
    bool playSoundWithOffset = true;
    int maxActiveSounds = 64;
};

struct MinMaxCondition {
    std::optional<double> min;
    std::optional<double> max;

    bool is(double value) const;
    double randomValue(std::mt19937_64& random) const;
};

struct FadeCondition : MinMaxCondition {
    std::optional<double> fade;
    double volume(double value) const;
    double relativeVolume(double minimum, double value, double maximum) const;
};

struct TimeCurve {
    std::vector<std::pair<double, double>> points;
    bool angle = false;

    double value(double input) const;
};

struct SoundProperties {
    std::optional<int> transition;
    double pitch = 1.0;
    std::optional<double> fadeVolume;
    std::optional<double> fadeInVolume;
    std::optional<double> fadeOutVolume;
    std::optional<double> fadePitch;
    std::optional<double> fadeInPitch;
    std::optional<double> fadeOutPitch;
    std::optional<double> mute;
    std::optional<double> mutePriority;
    bool randomOffset = true;
    MinMaxCondition pause;
    MinMaxCondition length;
    std::optional<double> underwaterPitchMin;
    std::optional<double> underwaterPitchMax;
    double underwaterPitchDistanceFactor = 1.0;

    double fadeInVolumeValue(double fallback) const;
    double fadeOutVolumeValue(double fallback) const;
    double fadeInPitchValue(double fallback) const;
    double fadeOutPitchValue(double fallback) const;
    double pitchValue(double underwater) const;
};

struct Selection {
    double conditionVolume = 1.0;
    double settingVolume = 1.0;
    SoundProperties properties;

    double volume() const { return conditionVolume * settingVolume; }
    void mulCondition(double value) { conditionVolume *= value; }
    void mulSetting(double value) { settingVolume *= value; }
    void mulVolume(const Selection& other) {
        mulCondition(other.conditionVolume);
        mulSetting(other.settingVolume);
    }
};

struct EntityCondition {
    FadeCondition distance;
    FadeCondition distanceX;
    FadeCondition distanceY;
    FadeCondition distanceZ;
    FadeCondition count;
    std::vector<std::string> types;
    std::vector<std::string> badTypes;
    double value(const Environment& environment) const;
};

struct Condition;
using ConditionPtr = std::shared_ptr<Condition>;

struct Condition {
    std::optional<bool> always;
    double volume = 1.0;
    double nightVolume = 1.0;
    double dayVolume = 1.0;
    std::optional<TimeCurve> time;
    std::string biomeType = "surface";
    std::vector<std::string> biomes;
    std::vector<std::string> badBiomes;
    std::optional<bool> raining;
    std::optional<bool> overallRaining;
    std::optional<bool> snowing;
    std::optional<bool> storming;
    std::optional<FadeCondition> underwater;
    std::optional<FadeCondition> relativeHeight;
    std::optional<FadeCondition> absoluteHeight;
    std::optional<FadeCondition> minHeightRelative;
    std::optional<FadeCondition> maxHeightRelative;
    std::optional<FadeCondition> light;
    std::optional<FadeCondition> blockLight;
    std::optional<FadeCondition> skyLight;
    std::optional<FadeCondition> air;
    std::optional<FadeCondition> temperature;
    std::optional<FadeCondition> sky;
    std::vector<std::string> features;
    std::vector<std::string> badFeatures;
    std::vector<std::string> regions;
    std::vector<std::string> badRegions;
    std::optional<EntityCondition> entity;
    std::vector<ConditionPtr> variants;
    SoundProperties properties;

    static ConditionPtr parse(const std::string& jsonText, const std::string& sourceName);
    std::optional<Selection> value(const Environment& environment, class Engine& engine,
                                   int depth = 0) const;
};

struct FeatureSelection;
using FeatureSelectionPtr = std::shared_ptr<FeatureSelection>;

struct FeatureSelection {
    std::vector<std::string> groups;
    std::vector<FeatureSelectionPtr> andConditions;
    std::vector<FeatureSelectionPtr> orConditions;
    std::vector<FeatureSelectionPtr> notConditions;
    std::optional<double> lowWeight;
    std::optional<double> highWeight;
    std::optional<double> lowCount;
    std::optional<double> highCount;

    double volume(const std::map<std::string, BlockDistribution>& distribution) const;
};

struct Feature {
    std::string name;
    FeatureSelection selection;
};

struct BlockGroup {
    std::string name;
    std::vector<std::string> patterns;
};

struct Sound {
    std::string name;
    std::string fullName;
    std::vector<std::string> eventFiles;
    std::vector<std::string> filePaths;
    std::vector<std::string> categories;
    ConditionPtr condition;
    SoundProperties properties;
    double volumeSetting = 1.0;

    bool active = false;
    bool hasPrimary = false;
    bool hasSecondary = false;
    std::uint64_t primaryChannel = 0;
    std::uint64_t secondaryChannel = 0;
    int primaryIndex = 0;
    int secondaryIndex = 0;
    int primaryTicks = 0;
    int secondaryTicks = 0;
    int primaryDuration = -1;
    int secondaryDuration = -1;
    bool primaryLoop = true;
    bool secondaryLoop = true;
    double aimedConditionVolume = 0.0;
    double aimedOutputVolume = 0.0;
    double currentConditionVolume = 0.0;
    double currentOutputVolume = 0.0;
    double aimedPitch = 1.0;
    double primaryPitch = 1.0;
    double secondaryPitch = 1.0;
    int pauseTimer = -1;
    int transition = 0;
    int transitionTime = 0;
    SoundProperties currentProperties;
};

struct Region {
    std::string name;
    ConditionPtr condition;
    std::vector<Sound> sounds;
    double volumeSetting = 1.0;
    bool active = false;
    std::optional<Selection> selection;
};

struct Category {
    std::string name;
    std::string parent;
    ConditionPtr condition;
    std::vector<std::size_t> children;
    std::size_t parentIndex = static_cast<std::size_t>(-1);
    double volumeSetting = 1.0;
    std::optional<Selection> selection;
};

struct Dimension {
    std::string name;
    std::vector<std::string> dimensionNames;
    std::vector<std::string> badDimensionNames;
    bool mute = false;
    std::optional<bool> night;
    std::optional<bool> rain;
    std::optional<bool> storm;
    std::optional<int> averageHeight;
    ConditionPtr biomeSelector;
    std::map<std::string, ConditionPtr> biomeTypeSelectors;
    std::vector<Region> regions;
    double volumeSetting = 1.0;
};

struct EngineSettings {
    int environmentTickTime = 40;
    int soundTickTime = 4;
    int averageHeightScanDistance = 2;
    int averageHeightScanCount = 5;
    int biomeScanDistance = 5;
    int biomeScanCount = 3;
    int airPocketCount = 50000;
    std::vector<std::pair<int, double>> airPocketGroups;
    int airDistance = 25;
    int airSkyDistance = 13;
    double airSkyWeight = 50;
    double airMin = 0.1;
    double airMax = 0.5;
    double skyDistance = 20;
    int skyMinCount = 10;
    int skyMaxCount = 100;
    double fadeVolume = 0.005;
    double fadePitch = 0.005;
    std::vector<std::string> solids;
    std::vector<std::string> water;
    std::vector<std::string> biomeTypes = {"surface", "underground"};
    std::string defaultBiomeType = "surface";
};

class Engine {
public:
    Engine(std::filesystem::path resourceRoot, AudioBackend& audio, RuntimeConfig config = {});
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    bool load();
    void reset();
    void update(World& world, Vec3 playerPosition, float eyeY);

    std::size_t regionCount() const { return generalRegions_.size(); }
    std::size_t dimensionCount() const { return dimensions_.size(); }
    std::size_t categoryCount() const { return categories_.size(); }
    std::size_t activeSoundCount() const;
    const Environment& environment() const { return environment_; }
    const RuntimeConfig& config() const { return config_; }
    void setEnabled(bool enabled) { config_.enabled = enabled; }
    void setVolume(double volume) { config_.volume = std::clamp(volume, 0.0, 2.0); }
    void setMuted(bool muted) { config_.enabled = !muted; }

private:
    struct SoundRegistryEntry {
        std::string relativePath;
    };

    void loadEngineSettings(const std::string& text);
    void loadBlockGroups();
    void loadSoundRegistry();
    void loadSoundCollections();
    void loadCategories();
    void loadFeatures();
    void loadGeneralRegions();
    void loadDimensions();
    void resolveReferences();
    void analyzeTerrain(World& world);
    void analyzeBiomes(World& world, Vec3 playerPosition);
    void analyzeFast(World& world, Vec3 playerPosition, float eyeY);
    void selectDimensionAndBiomes();
    void updateCategories();
    void updateRegions();
    void fastTick();
    void updateSoundAim(Sound& sound, const std::optional<Selection>& regionSelection);
    void fastTickSound(Sound& sound, double muteFactor);
    void startPrimary(Sound& sound);
    void startSecondary(Sound& sound, int index);
    void stopPrimary(Sound& sound);
    void stopSecondary(Sound& sound);
    void stopAllSounds();
    int randomFile(const Sound& sound, std::optional<int> except = std::nullopt);
    Region* findRegion(const std::string& name);
    const Region* findRegion(const std::string& name) const;
    const Dimension* currentDimension() const { return currentDimension_; }
    std::optional<Selection> regionValue(const std::string& name, int depth = 0);
    bool matchesBiome(const std::string& biome, const std::vector<std::string>& patterns) const;
    bool matchesBlockGroup(const BlockGroup& group, const std::string& blockId) const;
    bool isSolidForScan(const BlockSample& block) const;
    double airWeightFactor(int distance) const;
    std::string resolveEventPath(const std::string& eventName) const;
    std::string resolveSoundPath(const std::string& resourceName) const;
    std::map<std::string, std::string> soundPathRegistry() const;

    friend struct Condition;
    friend struct EntityCondition;

    std::filesystem::path resourceRoot_;
    AudioBackend& audio_;
    RuntimeConfig config_;
    EngineSettings settings_;
    Environment environment_;
    std::mt19937_64 random_;
    std::uint64_t tick_ = 0;
    const Dimension* currentDimension_ = nullptr;

    std::vector<BlockGroup> blockGroups_;
    std::unordered_map<std::string, std::size_t> blockGroupIndices_;
    BlockGroup considerSolid_;
    std::map<std::string, Feature> features_;
    std::map<std::string, std::vector<Sound>> soundCollections_;
    std::map<std::string, SoundRegistryEntry> soundRegistry_;
    std::map<std::string, Category> categories_;
    std::vector<std::size_t> sortedCategories_;
    std::map<std::string, Region> generalRegions_;
    std::vector<Dimension> dimensions_;
    BlockGroup considerWater_;
};

std::string normalizeId(std::string value);
std::vector<std::string> toStringList(const std::string& jsonText, const char* key);
bool wildcardMatch(std::string_view value, std::string_view pattern);

} // namespace as6
