#pragma once

#include "as6/Engine.hpp"

#include <pl/memory/Hook.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace as6 {

class FmodAudio final : public AudioBackend {
public:
    static FmodAudio& get();

    bool initialize(const std::filesystem::path& resourceRoot, bool allowLoad);
    void shutdown();
    bool hasSystem() const;
    void setUseMasterGroup(bool value) { useMasterGroup_ = value; }
    void onSystemReady(void* system);

    std::uint64_t play(const std::string& relativePath, bool loop, float volume, float pitch,
                       bool randomOffset) override;
    void update(std::uint64_t channel, float volume, float pitch) override;
    bool isPlaying(std::uint64_t channel) override;
    void stop(std::uint64_t channel) override;
    void setPosition(float x, float y, float z) override;

private:
    FmodAudio() = default;
    void* getOrCreateSound(void* system, const std::string& path, bool loop);
    void* getOutputGroup(void* system);
    void clearSoundCache();

    std::filesystem::path resourceRoot_;
    void* handle_ = nullptr;
    std::atomic<void*> system_{nullptr};
    std::atomic<bool> useMasterGroup_{false};
    std::mutex mutex_;
    // Player/listener position, updated each tick so 3D sounds sit at distance 0
    // (full volume) and the FMOD listener tracks the camera.
    std::atomic<float> posX_{0.0f};
    std::atomic<float> posY_{0.0f};
    std::atomic<float> posZ_{0.0f};
    void apply3DAttributes(void* channel);
    std::unordered_map<std::string, void*> soundCache_;
    void* outputGroup_ = nullptr;
    pl::memory::HookHandle createHook_;
    pl::memory::HookHandle initHook_;
    pl::memory::HookHandle updateHook_;
};

} // namespace as6
