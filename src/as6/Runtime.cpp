#include "as6/Runtime.hpp"

#include <pl/ModMenu.hpp>

#include <fstream>
#include <iostream>
#include <sstream>

#if defined(_WIN32)
#define AS6_EXPORT __declspec(dllexport)
#else
#define AS6_EXPORT __attribute__((visibility("default")))
#endif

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

bool Runtime::load(const PLModInfo* info) {
    try {
        if (!info || !info->mod_root_path) return false;
        const auto root = std::filesystem::path(info->mod_root_path);
        configFile_ = root / "config.txt";
        resourceRoot_ = root / "assets" / "ambientsounds";
        modId_ = info->mod_id ? info->mod_id : std::string(ModId);
        loadConfig();
        FmodAudio::get().initialize(resourceRoot_, false);
        engine_ = std::make_unique<Engine>(resourceRoot_, FmodAudio::get());
        if (!engine_->load()) return false;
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

bool Runtime::enable() {
    if (!loaded_ || !engine_) return false;
    if (!BedrockBridge::get().install(*engine_)) return false;
    enabled_ = true;
    return true;
}

bool Runtime::disable() {
    if (!enabled_) return true;
    BedrockBridge::get().uninstall();
    if (engine_) engine_->reset();
    enabled_ = false;
    saveConfig();
    return true;
}

bool Runtime::unload() {
    disable();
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
    file << "master_volume=" << formatFloat(settings_.masterVolume) << '\n'
         << "muted=" << (settings_.muted ? 1 : 0) << '\n';
}

bool Runtime::applyKeyValue(std::string_view key, std::string_view value) {
    const std::string text(value);
    if (key == "master_volume") settings_.masterVolume = std::clamp(parseFloat(text, 100.0f) / 100.0f, 0.0f, 2.0f);
    else if (key == "muted") settings_.muted = text == "1" || text == "true";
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

extern "C" AS6_EXPORT bool PLMod_Load(JavaVM*, const PLModInfo* info) {
    return as6::Runtime::get().load(info);
}

extern "C" AS6_EXPORT bool PLMod_Enable() {
    return as6::Runtime::get().enable();
}

extern "C" AS6_EXPORT bool PLMod_Disable() {
    return as6::Runtime::get().disable();
}

extern "C" AS6_EXPORT bool PLMod_Unload() {
    return as6::Runtime::get().unload();
}
