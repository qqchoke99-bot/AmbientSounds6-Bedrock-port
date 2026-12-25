#include "as6/Engine.hpp"

#include <nlohmann/json.hpp>

#include <cctype>
#include <sstream>
#include <utility>

namespace as6 {
namespace {

using json = nlohmann::json;

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

json parseJson(const std::string& text, const std::string& source) {
    try {
        return json::parse(text);
    } catch (const std::exception& error) {
        throw std::runtime_error(source + ": " + error.what());
    }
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

std::optional<double> number(const json& object, const char* key) {
    if (!object.contains(key) || object[key].is_null()) return std::nullopt;
    if (object[key].is_number()) return object[key].get<double>();
    if (object[key].is_string()) {
        try {
            return std::stod(object[key].get<std::string>());
        } catch (...) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

MinMaxCondition parseMinMax(const json& object) {
    MinMaxCondition result;
    result.min = number(object, "min");
    result.max = number(object, "max");
    return result;
}

FadeCondition parseFade(const json& object) {
    FadeCondition result;
    const auto base = parseMinMax(object);
    result.min = base.min;
    result.max = base.max;
    result.fade = number(object, "fade");
    return result;
}

SoundProperties parseProperties(const json& object) {
    SoundProperties result;
    if (object.contains("transition") && object["transition"].is_number_integer()) {
        result.transition = object["transition"].get<int>();
    }
    if (const auto value = number(object, "pitch")) result.pitch = *value;
    result.fadeVolume = number(object, "fade-volume");
    result.fadeInVolume = number(object, "fade-in-volume");
    result.fadeOutVolume = number(object, "fade-out-volume");
    result.fadePitch = number(object, "fade-pitch");
    result.fadeInPitch = number(object, "fade-in-pitch");
    result.fadeOutPitch = number(object, "fade-out-pitch");
    result.mute = number(object, "mute");
    result.mutePriority = number(object, "mute-priority");
    if (object.contains("random-offset") && object["random-offset"].is_boolean()) {
        result.randomOffset = object["random-offset"].get<bool>();
    }
    if (object.contains("pause") && object["pause"].is_object()) {
        result.pause = parseMinMax(object["pause"]);
    }
    if (object.contains("length") && object["length"].is_object()) {
        result.length = parseMinMax(object["length"]);
    }
    if (object.contains("underwater-pitch") && object["underwater-pitch"].is_object()) {
        const auto& pitch = object["underwater-pitch"];
        result.underwaterPitchMin = number(pitch, "min");
        result.underwaterPitchMax = number(pitch, "max");
        if (const auto value = number(pitch, "distance-factor")) {
            result.underwaterPitchDistanceFactor = *value;
        }
    }
    return result;
}

TimeCurve parseTime(const json& object) {
    TimeCurve result;
    if (object.is_string()) {
        const auto name = object.get<std::string>();
        if (name == "day") result.points = {{5.0, 0.0}, {6.0, 1.0}, {17.0, 1.0}, {18.0, 0.0}};
        else if (name == "night") {
            result.points = {{0.0, 1.0}, {4.0, 1.0}, {5.0, 0.0}, {19.0, 0.0},
                             {20.0, 1.0}, {24.0, 1.0}};
        } else if (name == "sunrise") result.points = {{5.0, 0.0}, {6.0, 1.0}, {7.0, 0.0}};
        else if (name == "sunset") result.points = {{17.0, 0.0}, {18.0, 1.0}, {19.0, 0.0}};
        else if (name == "noon") result.points = {{10.0, 0.0}, {10.5, 1.0}, {13.0, 1.0}, {13.5, 0.0}};
        else if (name == "midnight") {
            result.points = {{0.0, 1.0}, {1.0, 1.0}, {1.5, 0.0}, {22.5, 0.0},
                             {23.0, 1.0}, {24.0, 1.0}};
        }
        return result;
    }
    if (object.is_array()) {
        for (const auto& item : object) {
            if (!item.is_string()) continue;
            TimeCurve part = parseTime(item);
            result.points.insert(result.points.end(), part.points.begin(), part.points.end());
        }
        std::sort(result.points.begin(), result.points.end());
        return result;
    }
    if (!object.is_object()) return result;
    result.angle = object.contains("type") && object["type"].is_string() &&
                   lower(object["type"].get<std::string>()) == "angle";
    for (const auto& item : object.items()) {
        try {
            const double key = std::stod(item.key());
            if (item.value().is_number()) result.points.emplace_back(key, item.value().get<double>());
        } catch (...) {
            // Non-numeric metadata keys, including "type", are intentionally ignored.
        }
    }
    std::sort(result.points.begin(), result.points.end());
    return result;
}

std::optional<EntityCondition> parseEntity(const json& object) {
    if (!object.contains("entity") || !object["entity"].is_object()) return std::nullopt;
    const auto& source = object["entity"];
    EntityCondition result;
    if (source.contains("distance") && source["distance"].is_object()) result.distance = parseFade(source["distance"]);
    if (source.contains("distance-x") && source["distance-x"].is_object()) result.distanceX = parseFade(source["distance-x"]);
    if (source.contains("distance-y") && source["distance-y"].is_object()) result.distanceY = parseFade(source["distance-y"]);
    if (source.contains("distance-z") && source["distance-z"].is_object()) result.distanceZ = parseFade(source["distance-z"]);
    if (source.contains("count") && source["count"].is_object()) result.count = parseFade(source["count"]);
    result.types = stringArray(source.contains("type") ? source["type"] : json());
    result.badTypes = stringArray(source.contains("bad-type") ? source["bad-type"] : json());
    return result;
}

void overlayProperties(SoundProperties& target, const SoundProperties& source) {
    auto overlay = [](auto& destination, const auto& value) {
        if (value.has_value()) destination = value;
    };
    overlay(target.transition, source.transition);
    target.pitch = source.pitch;
    overlay(target.fadeVolume, source.fadeVolume);
    overlay(target.fadeInVolume, source.fadeInVolume);
    overlay(target.fadeOutVolume, source.fadeOutVolume);
    overlay(target.fadePitch, source.fadePitch);
    overlay(target.fadeInPitch, source.fadeInPitch);
    overlay(target.fadeOutPitch, source.fadeOutPitch);
    overlay(target.mute, source.mute);
    overlay(target.mutePriority, source.mutePriority);
    target.randomOffset = source.randomOffset;
    if (source.pause.min || source.pause.max) target.pause = source.pause;
    if (source.length.min || source.length.max) target.length = source.length;
    overlay(target.underwaterPitchMin, source.underwaterPitchMin);
    overlay(target.underwaterPitchMax, source.underwaterPitchMax);
    target.underwaterPitchDistanceFactor = source.underwaterPitchDistanceFactor;
}

Selection baseSelection(const Condition& condition) {
    Selection result;
    result.settingVolume = condition.volume;
    result.properties = condition.properties;
    return result;
}

bool matchesAny(std::string_view value, const std::vector<std::string>& patterns) {
    for (const auto& pattern : patterns) {
        if (wildcardMatch(value, normalizeId(pattern))) return true;
    }
    return false;
}

} // namespace

std::string normalizeId(std::string value) {
    value = lower(value);
    if (value.rfind("minecraft:", 0) == 0) value.erase(0, 10);
    return value;
}

std::vector<std::string> toStringList(const std::string& jsonText, const char* key) {
    const auto object = parseJson(jsonText, key);
    if (object.is_array()) return object.get<std::vector<std::string>>();
    return stringArray(object.contains(key) ? object[key] : json());
}

bool wildcardMatch(std::string_view value, std::string_view pattern) {
    if (pattern == "*") return true;
    std::size_t valueIndex = 0;
    std::size_t patternIndex = 0;
    std::size_t star = std::string_view::npos;
    std::size_t starValue = 0;
    while (valueIndex < value.size()) {
        if (patternIndex < pattern.size() && (pattern[patternIndex] == value[valueIndex] || pattern[patternIndex] == '?')) {
            ++valueIndex;
            ++patternIndex;
        } else if (patternIndex < pattern.size() && pattern[patternIndex] == '*') {
            star = patternIndex++;
            starValue = valueIndex;
        } else if (star != std::string_view::npos) {
            patternIndex = star + 1;
            valueIndex = ++starValue;
        } else {
            return false;
        }
    }
    while (patternIndex < pattern.size() && pattern[patternIndex] == '*') ++patternIndex;
    return patternIndex == pattern.size();
}

bool MinMaxCondition::is(double value) const {
    if (min && value < *min) return false;
    if (max && value > *max) return false;
    return true;
}

double MinMaxCondition::randomValue(std::mt19937_64& random) const {
    const double minimum = min.value_or(0.0);
    const double maximum = max.value_or(minimum);
    if (maximum <= minimum) return minimum;
    std::uniform_real_distribution<double> distribution(minimum, maximum);
    return distribution(random);
}

double FadeCondition::volume(double value) const {
    if (!is(value)) return 0.0;
    if (!fade || *fade <= 0.0) return 1.0;
    double result = 1.0;
    if (min) result = std::clamp(std::abs(value - *min) / *fade, 0.0, 1.0);
    if (max) result = std::min(result, std::clamp(std::abs(value - *max) / *fade, 0.0, 1.0));
    return result;
}

double FadeCondition::relativeVolume(double minimum, double value, double maximum) const {
    if (!fade) return is(value) ? 1.0 : 0.0;
    const double result = volume(value);
    if (result >= 1.0) return result;
    return std::max(volume(minimum), volume(maximum));
}

double TimeCurve::value(double input) const {
    if (points.empty()) return 1.0;
    if (points.size() == 1) return points.front().second;
    std::vector<std::pair<double, double>> extended = points;
    const double period = angle ? 360.0 : 24.0;
    extended.emplace_back(points.front().first - period, points.front().second);
    extended.emplace_back(points.back().first + period, points.back().second);
    for (std::size_t i = 0; i + 1 < extended.size(); ++i) {
        const auto [x0, y0] = extended[i];
        const auto [x1, y1] = extended[i + 1];
        if (x1 <= x0) continue;
        if (input >= x0 && input <= x1) {
            const double t = (input - x0) / (x1 - x0);
            return y0 + (y1 - y0) * t;
        }
    }
    return input < extended.front().first ? extended.front().second : extended.back().second;
}

double SoundProperties::fadeInVolumeValue(double fallback) const {
    return fadeInVolume.value_or(fadeVolume.value_or(fallback));
}

double SoundProperties::fadeOutVolumeValue(double fallback) const {
    return fadeOutVolume.value_or(fadeVolume.value_or(fallback));
}

double SoundProperties::fadeInPitchValue(double fallback) const {
    return fadeInPitch.value_or(fadePitch.value_or(fallback));
}

double SoundProperties::fadeOutPitchValue(double fallback) const {
    return fadeOutPitch.value_or(fadePitch.value_or(fallback));
}

double SoundProperties::pitchValue(double underwater) const {
    if (!underwaterPitchMin && !underwaterPitchMax) return pitch;
    const double minimum = underwaterPitchMin.value_or(0.0);
    const double maximum = underwaterPitchMax.value_or(minimum + 1.0);
    const double range = std::max(0.001, maximum - minimum);
    return pitch + underwater / range * underwaterPitchDistanceFactor;
}

double EntityCondition::value(const Environment& environment) const {
    double highest = 0.0;
    int counted = 0;
    for (const auto& entity : environment.entities) {
        if (!types.empty() && !matchesAny(entity.type, types)) continue;
        if (!badTypes.empty() && matchesAny(entity.type, badTypes)) continue;
        double current = 1.0;
        if (distance.min || distance.max) current *= distance.volume(entity.distance);
        if (distanceX.min || distanceX.max) current *= distanceX.volume(entity.position.x - environment.playerPosition.x);
        if (distanceY.min || distanceY.max) current *= distanceY.volume(entity.position.y - environment.playerPosition.y);
        if (distanceZ.min || distanceZ.max) current *= distanceZ.volume(entity.position.z - environment.playerPosition.z);
        counted++;
        highest = std::max(highest, current);
    }
    if (count.min || count.max) highest *= count.volume(counted);
    return highest;
}

double FeatureSelection::volume(const std::map<std::string, BlockDistribution>& distribution) const {
    double result = 1.0;
    if (lowWeight || highWeight || lowCount || highCount) {
        BlockDistribution collected;
        for (const auto& group : groups) {
            if (const auto it = distribution.find(group); it != distribution.end()) {
                collected.count += it->second.count;
                collected.percentage += it->second.percentage;
            }
        }
        if (lowWeight && *lowWeight > collected.percentage) return 0.0;
        if (highWeight && *highWeight >= collected.percentage) {
            const double low = lowWeight.value_or(0.0);
            if (*highWeight > low) result *= (collected.percentage - low) / (*highWeight - low);
        }
        if (lowCount && *lowCount > collected.count) return 0.0;
        if (highCount && *highCount >= collected.count) {
            const double low = lowCount.value_or(0.0);
            if (*highCount > low) result *= (collected.count - low) / (*highCount - low);
        }
    }
    for (const auto& child : andConditions) result *= child->volume(distribution);
    if (!orConditions.empty()) {
        double combined = 0.0;
        for (const auto& child : orConditions) combined = std::max(combined, child->volume(distribution));
        result *= combined;
    }
    for (const auto& child : notConditions) {
        if (child->volume(distribution) > 0.0) return 0.0;
    }
    return result;
}

double AirPocket::volume(const std::vector<std::string>& names) const {
    double result = 0.0;
    for (const auto& name : names) {
        if (const auto it = features.find(name); it != features.end()) result = std::max(result, it->second);
    }
    return result;
}

ConditionPtr Condition::parse(const std::string& text, const std::string& sourceName) {
    const json object = parseJson(text, sourceName);
    auto result = std::make_shared<Condition>();
    if (object.contains("always") && object["always"].is_boolean()) result->always = object["always"].get<bool>();
    if (const auto value = number(object, "volume")) result->volume = std::clamp(*value, 0.0, 1.0);
    if (const auto value = number(object, "night")) result->nightVolume = std::clamp(*value, 0.0, 1.0);
    if (const auto value = number(object, "day")) result->dayVolume = std::clamp(*value, 0.0, 1.0);
    if (object.contains("time")) result->time = parseTime(object["time"]);
    if (object.contains("biome-type") && object["biome-type"].is_string()) result->biomeType = object["biome-type"].get<std::string>();
    result->biomes = stringArray(object.contains("biomes") ? object["biomes"] : json());
    result->badBiomes = stringArray(object.contains("bad-biomes") ? object["bad-biomes"] : json());
    if (object.contains("raining") && object["raining"].is_boolean()) result->raining = object["raining"].get<bool>();
    if (object.contains("overall-raining") && object["overall-raining"].is_boolean()) result->overallRaining = object["overall-raining"].get<bool>();
    if (object.contains("snowing") && object["snowing"].is_boolean()) result->snowing = object["snowing"].get<bool>();
    if (object.contains("storming") && object["storming"].is_boolean()) result->storming = object["storming"].get<bool>();
    if (object.contains("underwater") && object["underwater"].is_object()) result->underwater = parseFade(object["underwater"]);
    if (object.contains("relative-height") && object["relative-height"].is_object()) result->relativeHeight = parseFade(object["relative-height"]);
    if (object.contains("absolute-height") && object["absolute-height"].is_object()) result->absoluteHeight = parseFade(object["absolute-height"]);
    if (object.contains("min-height-relative") && object["min-height-relative"].is_object()) result->minHeightRelative = parseFade(object["min-height-relative"]);
    if (object.contains("max-height-relative") && object["max-height-relative"].is_object()) result->maxHeightRelative = parseFade(object["max-height-relative"]);
    if (object.contains("light") && object["light"].is_object()) result->light = parseFade(object["light"]);
    if (object.contains("block-light") && object["block-light"].is_object()) result->blockLight = parseFade(object["block-light"]);
    if (object.contains("sky-light") && object["sky-light"].is_object()) result->skyLight = parseFade(object["sky-light"]);
    if (object.contains("air") && object["air"].is_object()) result->air = parseFade(object["air"]);
    if (object.contains("temperature") && object["temperature"].is_object()) result->temperature = parseFade(object["temperature"]);
    if (object.contains("sky") && object["sky"].is_object()) result->sky = parseFade(object["sky"]);
    result->features = stringArray(object.contains("features") ? object["features"] : json());
    result->badFeatures = stringArray(object.contains("bad-features") ? object["bad-features"] : json());
    result->regions = stringArray(object.contains("regions") ? object["regions"] : json());
    result->badRegions = stringArray(object.contains("bad-regions") ? object["bad-regions"] : json());
    result->entity = parseEntity(object);
    result->properties = parseProperties(object);
    if (object.contains("variants") && object["variants"].is_array()) {
        for (const auto& item : object["variants"]) {
            result->variants.push_back(Condition::parse(item.dump(), sourceName + "#variant"));
        }
    }
    return result;
}

std::optional<Selection> Condition::value(const Environment& environment, Engine& engine, int depth) const {
    if (environment.muted) return std::nullopt;
    if (always) {
        if (!*always) return std::nullopt;
        return baseSelection(*this);
    }
    if (depth > 16 || volume <= 0.0 || (environment.night ? nightVolume <= 0.0 : dayVolume <= 0.0)) {
        return std::nullopt;
    }
    if (raining && *raining != environment.raining) return std::nullopt;
    if (overallRaining && *overallRaining != (environment.rainSurfaceVolume > 0.0)) return std::nullopt;
    if (snowing && *snowing != environment.snowing) return std::nullopt;
    if (storming && *storming != environment.thundering) return std::nullopt;
    if (!badFeatures.empty() && environment.airPocket.volume(badFeatures) > 0.0) return std::nullopt;

    Selection selection = baseSelection(*this);
    selection.mulCondition(environment.night ? nightVolume : dayVolume);
    if (time) {
        const double timeValue = time->value(time->angle ? environment.sunAngle : environment.dayTimeHour);
        if (timeValue <= 0.0) return std::nullopt;
        selection.mulCondition(timeValue);
    }
    for (const auto& region : badRegions) {
        if (const auto* value = engine.findRegion(region); value && value->active) return std::nullopt;
    }
    if (!regions.empty()) {
        std::optional<Selection> highest;
        for (const auto& region : regions) {
            auto candidate = engine.regionValue(region, depth + 1);
            if (candidate && (!highest || candidate->volume() > highest->volume())) highest = candidate;
            if (highest && highest->volume() >= 1.0) break;
        }
        if (!highest) return std::nullopt;
        selection.mulVolume(*highest);
    }
    if (!biomes.empty() || !badBiomes.empty()) {
        std::optional<double> highest;
        for (const auto& biome : environment.biomes) {
            if (!biomes.empty() && !engine.matchesBiome(biome.id, biomes)) continue;
            if (!badBiomes.empty() && engine.matchesBiome(biome.id, badBiomes)) return std::nullopt;
            if (!biomes.empty()) {
                double typeVolume = 1.0;
                if (const auto it = environment.biomeTypeVolumes.find(biomeType); it != environment.biomeTypeVolumes.end()) {
                    typeVolume = it->second;
                }
                const double value = biome.weight * typeVolume;
                if (!highest || value > *highest) highest = value;
            }
        }
        if (!biomes.empty() && !highest) return std::nullopt;
        if (highest) selection.mulCondition(*highest);
    }
    if (overallRaining && *overallRaining) selection.mulCondition(environment.rainSurfaceVolume);
    auto applyFade = [&](const std::optional<FadeCondition>& condition, double value) -> bool {
        if (!condition) return true;
        const double volume = condition->volume(value);
        if (volume <= 0.0) return false;
        selection.mulCondition(volume);
        return true;
    };
    if (!applyFade(underwater, environment.underwater)) return std::nullopt;
    if (relativeHeight) {
        const double value = relativeHeight->relativeVolume(environment.relativeMinHeight,
                                                            environment.relativeHeight,
                                                            environment.relativeMaxHeight);
        if (value <= 0.0) return std::nullopt;
        selection.mulCondition(value);
    }
    if (!applyFade(minHeightRelative, environment.relativeMinHeight)) return std::nullopt;
    if (!applyFade(maxHeightRelative, environment.relativeMaxHeight)) return std::nullopt;
    if (!applyFade(absoluteHeight, environment.absoluteHeight)) return std::nullopt;
    if (!applyFade(light, environment.airPocket.averageLight * 15.0)) return std::nullopt;
    if (!applyFade(blockLight, environment.airPocket.averageBlockLight * 15.0)) return std::nullopt;
    if (!applyFade(skyLight, environment.airPocket.averageSkyLight * 15.0)) return std::nullopt;
    if (!applyFade(air, environment.airPocket.air)) return std::nullopt;
    if (!applyFade(temperature, environment.temperature)) return std::nullopt;
    if (!applyFade(sky, environment.airPocket.sky)) return std::nullopt;
    if (!features.empty()) {
        const double value = environment.airPocket.volume(features);
        if (value <= 0.0) return std::nullopt;
        selection.mulCondition(value);
    }
    if (entity) {
        const double value = entity->value(environment);
        if (value <= 0.0) return std::nullopt;
        selection.mulCondition(value);
    }
    if (!variants.empty()) {
        std::optional<Selection> best;
        for (const auto& variant : variants) {
            auto candidate = variant->value(environment, engine, depth + 1);
            if (candidate && (!best || candidate->volume() > best->volume())) best = candidate;
        }
        if (!best) return std::nullopt;
        selection.mulVolume(*best);
        overlayProperties(selection.properties, best->properties);
    }
    return selection;
}

} // namespace as6
