#pragma once

#include "as6/Engine.hpp"

#include <pl/memory/Hook.hpp>

#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace as6 {

struct BedrockSignatures {
    std::uintptr_t normalTick = 0;
    std::uintptr_t clientInstanceUpdate = 0;
    std::uintptr_t clientInstanceGetLocalPlayer = 0;
    std::uintptr_t levelInit = 0;
    std::uintptr_t levelDtor = 0;
    std::uintptr_t time = 0;
    std::uintptr_t weatherIsRaining = 0;
    std::uintptr_t weatherGetRainLevel = 0;
    std::uintptr_t weatherIsLightning = 0;
    std::uintptr_t blockSourceGetBiome = 0;
    std::uintptr_t blockSourceGetBlock = 0;
    std::uintptr_t blockSourceGetDimensionId = 0;
    std::uintptr_t blockSourceGetBrightness = 0;
    std::uintptr_t biomeGetTemperature = 0;
    std::uintptr_t actorManagerList = 0;

    bool resolveAll();
};

class BedrockWorld final : public World {
public:
    BedrockWorld(void* player, void* level, void* dimension, void* blockSource, void* weather,
                 const BedrockSignatures& signatures);

    BlockSample block(int x, int y, int z) override;
    std::string biome(int x, int y, int z) override;
    double biomeTemperature(int x, int y, int z) override;
    int light(int x, int y, int z) override;
    std::string dimensionId() override;
    int timeOfDay() override;
    bool raining() override;
    bool thundering() override;
    bool rainingAt(int x, int y, int z) override;
    std::vector<EntitySample> nearbyEntities(Vec3 position) override;

private:
    void* player_ = nullptr;
    void* level_ = nullptr;
    void* dimension_ = nullptr;
    void* blockSource_ = nullptr;
    void* weather_ = nullptr;
    const BedrockSignatures& signatures_;
};

class BedrockBridge {
public:
    static BedrockBridge& get();
    bool install(Engine& engine);
    void uninstall();
    void resetEngine();

public:
    BedrockBridge() = default;
    void handleActor(void* actor);

    Engine* engine_ = nullptr;
    BedrockSignatures signatures_;
    friend void hookNormalTick(void* actor);
    friend bool hookClientInstanceUpdate(void* client, bool a2, bool a3);
    friend bool hookLevelInit(void* level, const void* levelName, void* levelSettings,
                              void* experiments, const void* levelId,
                              void* biomeOptLo, void* biomeOptHi);
    friend void* hookLevelDtor(void* level);
    void handleLevelInit(void* level);
    std::atomic<void*> clientInstance_{nullptr};
    std::atomic<void*> currentLevel_{nullptr};
    pl::memory::HookHandle normalTickHook_;
    pl::memory::HookHandle clientUpdateHook_;
    pl::memory::HookHandle levelInitHook_;
    pl::memory::HookHandle levelDtorHook_;
};

} // namespace as6
