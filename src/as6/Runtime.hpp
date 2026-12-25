#pragma once

#include "as6/Audio.hpp"
#include "as6/Bedrock.hpp"
#include "as6/Engine.hpp"
#include "as6/Version.hpp"

#include <pl/Mod.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace as6 {

struct Settings {
    double masterVolume = 1.0;
    bool muted = false;
};

class Runtime {
public:
    static Runtime& get();

    bool load(pl::mod::ModContext& context);
    bool enable(pl::mod::ModContext& context);
    bool disable(pl::mod::ModContext& context);
    bool unload(pl::mod::ModContext& context);

private:
    Runtime() = default;
    void loadConfig();
    void saveConfig() const;
    bool applyKeyValue(std::string_view key, std::string_view value);
    void registerMenu();
    void unregisterMenu();

    std::filesystem::path configFile_;
    std::filesystem::path resourceRoot_;
    std::string modId_ = std::string(ModId);
    Settings settings_;
    std::unique_ptr<Engine> engine_;
    bool loaded_ = false;
    bool enabled_ = false;
};

} // namespace as6
