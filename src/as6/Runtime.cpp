#include "as6/Runtime.hpp"

#include <pl/ModMenu.hpp>

#include <fstream>
#include <iostream>
#include <sstream>

namespace as6 {
namespace {

float parseFloat(const std::string& text, float fallback) {
    try { return std::stof(text); }
    catch (...) { return fallback; }
}

std::string formatFloat(double value) {
    std::ostringstream stream;
    stream.precision(4);
    stream << value;
    return stream.str();
}

} // namespace

Runtime& Runtime::get() {
    static Runtime instance;
    return instance;
}

bool Runtime::load(pl::mod::ModContext& context) {
    try {
        auto& logger = context.logger();
        const auto root = context.modRootPath();
        configFile_ = context.configDir() / "config.txt";
        modId_ = context.id();
        resourceRoot_ = context.resourceDir() / "ambientsounds";
        if (!std::filesystem::exists(resourceRoot_)) {
            resourceRoot_ = root / "assets" / "ambientsounds";
        }
        if (!std::filesystem::exists(resourceRoot_)) {
            resourceRoot_ = root / "ambientsounds";
        }
        logger.info("loading from {}", resourceRoot_.string());
        loadConfig();
        FmodAudio::get().initialize(resourceRoot_, false);
        engine_ = std::make_unique<Engine>(resourceRoot_, FmodAudio::get());
        if (!engine_->load()) {
            logger.error("engine resource load failed");
            return false;
        }
        logger.info("engine loaded");
        engine_->setVolume(settings_.masterVolume);
        engine_->setMuted(settings_.muted);
        registerMenu();
        loaded_ = true;
        return true;
    } catch (const std::exception& error) {
        std::cerr << "AmbientSounds load failed: " << error.what() << std::endl;
        return false;
    }
}

bool Runtime::enable(pl::mod::ModContext& context) {
    auto& logger = context.logger();
    logger.info("enable: loaded={} engine={}", loaded_, engine_ != nullptr);
    if (!loaded_ || !engine_) return false;
    FmodAudio::get().initialize(resourceRoot_, true);
    if (!BedrockBridge::get().install(*engine_)) {
        logger.error("Bedrock bridge install failed");
        return false;
    }
    enabled_ = true;
    logger.info("enabled");
    return true;
}

bool Runtime::disable(pl::mod::ModContext&) {
    if (!enabled_) return true;
    BedrockBridge::get().uninstall();
    if (engine_) engine_->reset();
    enabled_ = false;
    saveConfig();
    return true;
}

bool Runtime::unload(pl::mod::ModContext&) {
    if (enabled_) {
        BedrockBridge::get().uninstall();
        enabled_ = false;
    }
    if (engine_) engine_->reset();
    saveConfig();
    unregisterMenu();
    FmodAudio::get().shutdown();
    engine_.reset();
    loaded_ = false;
    return true;
}

void Runtime::loadConfig() {
    std::ifstream file(configFile_);
    if (!file) return;
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        const auto separator = line.find('=');
        if (separator == std::string::npos) continue;
        applyKeyValue(line.substr(0, separator), line.substr(separator + 1));
    }
}

void Runtime::saveConfig() const {
    if (configFile_.empty()) return;
    std::error_code code;
    std::filesystem::create_directories(configFile_.parent_path(), code);
    std::ofstream file(configFile_, std::ios::trunc);
    if (!file) return;
    // Persist the volume as a 0-100 percentage to match loadConfig (which divides
    // by 100) and the ModMenu slider range. Writing the normalized 0-2 value made
    // the next launch read 1.0/100 = 1% -- the "low volume on relaunch" bug.
    file << "master_volume=" << formatFloat(settings_.masterVolume * 100.0) << '\n'
         << "muted=" << (settings_.muted ? 1 : 0) << '\n';
}

bool Runtime::applyKeyValue(std::string_view key, std::string_view value) {
    const std::string text(value);
    if (key == "master_volume") {
        const double parsed = parseFloat(text, 100.0f);
        // New format stores a 0-100 percentage; old builds stored the normalized
        // 0-2 value. A value <= 2.0 can only be the old format (a 0-2% volume is
        // effectively silent), so treat it as already-normalized to migrate
        // existing configs without the user having to re-set the slider.
        settings_.masterVolume = std::clamp(parsed <= 2.0 ? parsed : parsed / 100.0, 0.0, 2.0);
    } else if (key == "muted") settings_.muted = text == "1" || text == "true";
    else return false;
    return true;
}

void Runtime::registerMenu() {
    using namespace pl::modmenu;
    (void)ModuleBuilder(modId_, "AmbientSounds")
        .description("Environmental ambience settings.")
        .modId(modId_)
        .defaultEnabled(true)
        .hideInHudEditor()
        .onConfigChanged([](std::string_view, std::string_view key, std::string_view value) {
            Runtime& self = Runtime::get();
            if (key == "master_volume") self.settings_.masterVolume = std::clamp(parseFloat(std::string(value), 100.0f) / 100.0f, 0.0f, 2.0f);
            else if (key == "muted") self.settings_.muted = value == "true";
            if (self.engine_) {
                self.engine_->setVolume(self.settings_.masterVolume);
                self.engine_->setMuted(self.settings_.muted);
            }
            self.saveConfig();
        })
        .config("master_volume", "Master", ConfigType::SliderInt, "100", "0", "100")
        .config("muted", "Muted", ConfigType::Toggle, "false")
        .registerModule();
}

void Runtime::unregisterMenu() {
    if (!modId_.empty()) pl::modmenu::unregisterModule(modId_);
}

} // namespace as6
