#include "as6/Audio.hpp"

#include <pl/memory/Hook.hpp>

#include <algorithm>
#include <cmath>
#include <dlfcn.h>
#include <random>

namespace as6 {
namespace {

using FMOD_RESULT = int;

constexpr unsigned int kFmodDefault = 0x00000000u;
constexpr unsigned int kFmodLoopNormal = 0x00000001u;
constexpr unsigned int kFmod2D = 0x00000008u;
constexpr unsigned int kFmodTimeUnitMs = 0x00000000u;

// FMOD_VECTOR { float x, y, z; }
struct FmodVector {
    float x;
    float y;
    float z;
};

using FnSystemCreate = FMOD_RESULT (*)(void**, unsigned int);
using FnSystemInit = FMOD_RESULT (*)(void*, int, unsigned int, void*);
using FnSystemUpdate = FMOD_RESULT (*)(void*);
using FnSystemCreateSound = FMOD_RESULT (*)(void*, const char*, unsigned int, void*, void**);
using FnSystemPlaySound = FMOD_RESULT (*)(void*, void*, void*, int, void**);
using FnSystemCreateChannelGroup = FMOD_RESULT (*)(void*, const char*, void**);
using FnSystemGetMasterChannelGroup = FMOD_RESULT (*)(void*, void**);
using FnChannelGroupAddGroup = FMOD_RESULT (*)(void*, void*, int, void**);
using FnSoundRelease = FMOD_RESULT (*)(void*);
using FnSoundSetMode = FMOD_RESULT (*)(void*, unsigned int);
using FnSoundSetLoopCount = FMOD_RESULT (*)(void*, int);
using FnSoundGetLength = FMOD_RESULT (*)(void*, unsigned int*, unsigned int);
using FnChannelSetPaused = FMOD_RESULT (*)(void*, int);
using FnChannelSetMode = FMOD_RESULT (*)(void*, unsigned int);
using FnChannelSetLoopCount = FMOD_RESULT (*)(void*, int);
using FnChannelSetVolume = FMOD_RESULT (*)(void*, float);
using FnChannelSetPitch = FMOD_RESULT (*)(void*, float);
using FnChannelSetPosition = FMOD_RESULT (*)(void*, unsigned int, unsigned int);
using FnChannelSet3DAttributes = FMOD_RESULT (*)(void*, const FmodVector*, const FmodVector*);
using FnSystemSet3DListenerAttributes =
    FMOD_RESULT (*)(void*, int, const FmodVector*, const FmodVector*, const FmodVector*, const FmodVector*);
using FnChannelIsPlaying = FMOD_RESULT (*)(void*, unsigned char*);
using FnChannelStop = FMOD_RESULT (*)(void*);

FnSystemCreate gOrigCreate = nullptr;
FnSystemInit gOrigInit = nullptr;
FnSystemUpdate gOrigUpdate = nullptr;
FnSystemCreateSound gCreateSound = nullptr;
FnSystemPlaySound gPlaySound = nullptr;
FnSystemCreateChannelGroup gCreateChannelGroup = nullptr;
FnSystemGetMasterChannelGroup gGetMasterChannelGroup = nullptr;
FnChannelGroupAddGroup gAddGroup = nullptr;
FnSoundRelease gReleaseSound = nullptr;
FnSoundSetMode gSoundSetMode = nullptr;
FnSoundSetLoopCount gSoundSetLoopCount = nullptr;
FnSoundGetLength gSoundGetLength = nullptr;
FnChannelSetPaused gChannelSetPaused = nullptr;
FnChannelSetMode gChannelSetMode = nullptr;
FnChannelSetLoopCount gChannelSetLoopCount = nullptr;
FnChannelSetVolume gChannelSetVolume = nullptr;
FnChannelSetPitch gChannelSetPitch = nullptr;
FnChannelSetPosition gChannelSetPosition = nullptr;
FnChannelSet3DAttributes gChannelSet3DAttributes = nullptr;
FnSystemSet3DListenerAttributes gSystemSet3DListenerAttributes = nullptr;
FnChannelIsPlaying gChannelIsPlaying = nullptr;
FnChannelStop gChannelStop = nullptr;

FMOD_RESULT hookSystemCreate(void** system, unsigned int version) {
    FMOD_RESULT result = gOrigCreate ? gOrigCreate(system, version) : -1;
    if (result == 0 && system && *system) FmodAudio::get().onSystemReady(*system);
    return result;
}

FMOD_RESULT hookSystemInit(void* system, int channels, unsigned int flags, void* extra) {
    FMOD_RESULT result = gOrigInit ? gOrigInit(system, channels, flags, extra) : -1;
    if (result == 0 && system) FmodAudio::get().onSystemReady(system);
    return result;
}

FMOD_RESULT hookSystemUpdate(void* system) {
    if (system && !FmodAudio::get().hasSystem()) FmodAudio::get().onSystemReady(system);
    return gOrigUpdate ? gOrigUpdate(system) : 0;
}

template <typename T>
void resolve(void* handle, const char* name, T& output) {
    output = reinterpret_cast<T>(dlsym(handle, name));
}

} // namespace

FmodAudio& FmodAudio::get() {
    static FmodAudio instance;
    return instance;
}

bool FmodAudio::initialize(const std::filesystem::path& resourceRoot, bool allowLoad) {
    resourceRoot_ = resourceRoot;
    if (!handle_) {
        handle_ = dlopen("libfmod.so", RTLD_NOLOAD);
        if (!handle_ && allowLoad) handle_ = dlopen("libfmod.so", RTLD_LAZY | RTLD_GLOBAL);
    }
    if (!handle_) return false;

    void* create = dlsym(handle_, "FMOD_System_Create");
    void* init = dlsym(handle_, "_ZN4FMOD6System4initEijPv");
    void* update = dlsym(handle_, "_ZN4FMOD6System6updateEv");
    resolve(handle_, "FMOD_System_CreateSound", gCreateSound);
    resolve(handle_, "FMOD_System_PlaySound", gPlaySound);
    resolve(handle_, "FMOD_System_CreateChannelGroup", gCreateChannelGroup);
    resolve(handle_, "FMOD_System_GetMasterChannelGroup", gGetMasterChannelGroup);
    resolve(handle_, "FMOD_ChannelGroup_AddGroup", gAddGroup);
    resolve(handle_, "FMOD_Sound_Release", gReleaseSound);
    resolve(handle_, "FMOD_Sound_SetMode", gSoundSetMode);
    resolve(handle_, "FMOD_Sound_SetLoopCount", gSoundSetLoopCount);
    resolve(handle_, "FMOD_Sound_GetLength", gSoundGetLength);
    resolve(handle_, "FMOD_Channel_SetPaused", gChannelSetPaused);
    resolve(handle_, "FMOD_Channel_SetMode", gChannelSetMode);
    resolve(handle_, "FMOD_Channel_SetLoopCount", gChannelSetLoopCount);
    resolve(handle_, "FMOD_Channel_SetVolume", gChannelSetVolume);
    resolve(handle_, "FMOD_Channel_SetPitch", gChannelSetPitch);
    resolve(handle_, "FMOD_Channel_SetPosition", gChannelSetPosition);
    resolve(handle_, "FMOD_Channel_Set3DAttributes", gChannelSet3DAttributes);
    resolve(handle_, "FMOD_System_Set3DListenerAttributes", gSystemSet3DListenerAttributes);
    resolve(handle_, "FMOD_Channel_IsPlaying", gChannelIsPlaying);
    resolve(handle_, "FMOD_Channel_Stop", gChannelStop);
    // Route ambience through the master sound channel group (not the UI group) so
    // it respects the in-game Sound volume and is treated as world audio.
    useMasterGroup_.store(true, std::memory_order_release);

    if (create && !createHook_.installed()) {
        createHook_ = pl::memory::HookHandle(create, reinterpret_cast<void*>(&hookSystemCreate),
                                             reinterpret_cast<void**>(&gOrigCreate));
    }
    if (init && !initHook_.installed()) {
        initHook_ = pl::memory::HookHandle(init, reinterpret_cast<void*>(&hookSystemInit),
                                           reinterpret_cast<void**>(&gOrigInit));
    }
    if (update && !updateHook_.installed()) {
        updateHook_ = pl::memory::HookHandle(update, reinterpret_cast<void*>(&hookSystemUpdate),
                                            reinterpret_cast<void**>(&gOrigUpdate));
    }
    return gCreateSound != nullptr && gPlaySound != nullptr;
}

bool FmodAudio::hasSystem() const {
    return system_.load(std::memory_order_acquire) != nullptr;
}

void FmodAudio::onSystemReady(void* system) {
    void* previous = system_.exchange(system, std::memory_order_acq_rel);
    if (previous != system) {
        std::lock_guard<std::mutex> lock(mutex_);
        clearSoundCache();
    }
}

void* FmodAudio::getOrCreateSound(void* system, const std::string& path, bool loop) {
    const std::string key = path + (loop ? "|loop" : "|once");
    if (const auto it = soundCache_.find(key); it != soundCache_.end()) return it->second;
    if (!gCreateSound) return nullptr;
    // 3D sound (no FMOD_2D): the ambience is positional world audio, not UI.
    const unsigned int mode = kFmodDefault | (loop ? kFmodLoopNormal : 0u);
    void* sound = nullptr;
    if (gCreateSound(system, path.c_str(), mode, nullptr, &sound) != 0 || !sound) return nullptr;
    if (gSoundSetMode) gSoundSetMode(sound, mode);
    if (gSoundSetLoopCount) gSoundSetLoopCount(sound, loop ? 0 : -1);
    soundCache_[key] = sound;
    return sound;
}

void* FmodAudio::getOutputGroup(void* system) {
    if (useMasterGroup_.load(std::memory_order_relaxed)) {
        if (gGetMasterChannelGroup) {
            void* master = nullptr;
            if (gGetMasterChannelGroup(system, &master) == 0 && master) return master;
        }
        return nullptr;
    }
    if (outputGroup_) return outputGroup_;
    if (!gCreateChannelGroup || !gGetMasterChannelGroup || !gAddGroup) return nullptr;
    void* group = nullptr;
    if (gCreateChannelGroup(system, "AmbientSounds", &group) != 0 || !group) return nullptr;
    void* master = nullptr;
    if (gGetMasterChannelGroup(system, &master) == 0 && master) {
        gAddGroup(master, group, 0, nullptr);
    }
    outputGroup_ = group;
    return group;
}

std::uint64_t FmodAudio::play(const std::string& relativePath, bool loop, float volume, float pitch,
                              bool randomOffset) {
    void* system = system_.load(std::memory_order_acquire);
    if (!system || !gPlaySound || relativePath.empty()) return 0;
    const std::filesystem::path path = resourceRoot_ / relativePath;
    std::lock_guard<std::mutex> lock(mutex_);
    void* sound = getOrCreateSound(system, path.string(), loop);
    if (!sound) return 0;
    void* channel = nullptr;
    void* group = getOutputGroup(system);
    if (gPlaySound(system, sound, group, 1, &channel) != 0 || !channel) return 0;
    const unsigned int mode = kFmodDefault | (loop ? kFmodLoopNormal : 0u);
    if (gChannelSetMode) gChannelSetMode(channel, mode);
    if (gChannelSetLoopCount) gChannelSetLoopCount(channel, loop ? 0 : -1);
    if (gChannelSetVolume) gChannelSetVolume(channel, std::clamp(volume, 0.0f, 2.0f));
    if (gChannelSetPitch) gChannelSetPitch(channel, std::clamp(pitch, 0.5f, 2.0f));
    apply3DAttributes(channel);
    if (randomOffset && gSoundGetLength && gChannelSetPosition) {
        unsigned int length = 0;
        if (gSoundGetLength(sound, &length, kFmodTimeUnitMs) == 0 && length > 0) {
            static thread_local std::mt19937_64 random{0xA11D1CE5ULL};
            std::uniform_int_distribution<unsigned int> distribution(0, length - 1);
            gChannelSetPosition(channel, distribution(random), kFmodTimeUnitMs);
        }
    }
    if (gChannelSetPaused && gChannelSetPaused(channel, 0) != 0) {
        if (gChannelStop) gChannelStop(channel);
        return 0;
    }
    return reinterpret_cast<std::uint64_t>(channel);
}

void FmodAudio::update(std::uint64_t channel, float volume, float pitch) {
    if (!channel) return;
    void* handle = reinterpret_cast<void*>(channel);
    if (gChannelSetVolume) gChannelSetVolume(handle, std::clamp(volume, 0.0f, 2.0f));
    if (gChannelSetPitch) gChannelSetPitch(handle, std::clamp(pitch, 0.5f, 2.0f));
    apply3DAttributes(handle);
}

void FmodAudio::apply3DAttributes(void* channel) {
    if (!channel || !gChannelSet3DAttributes) return;
    const FmodVector position{posX_.load(std::memory_order_relaxed),
                              posY_.load(std::memory_order_relaxed),
                              posZ_.load(std::memory_order_relaxed)};
    const FmodVector velocity{0.0f, 0.0f, 0.0f};
    gChannelSet3DAttributes(channel, &position, &velocity);
}

void FmodAudio::setPosition(float x, float y, float z) {
    posX_.store(x, std::memory_order_relaxed);
    posY_.store(y, std::memory_order_relaxed);
    posZ_.store(z, std::memory_order_relaxed);
    // Keep the FMOD listener on the camera so sounds positioned at the player
    // stay at distance 0 (no attenuation) while still being 3D world audio.
    void* system = system_.load(std::memory_order_acquire);
    if (system && gSystemSet3DListenerAttributes) {
        const FmodVector position{x, y, z};
        const FmodVector velocity{0.0f, 0.0f, 0.0f};
        const FmodVector forward{0.0f, 0.0f, 1.0f};
        const FmodVector up{0.0f, 1.0f, 0.0f};
        gSystemSet3DListenerAttributes(system, 0, &position, &velocity, &forward, &up);
    }
}

bool FmodAudio::isPlaying(std::uint64_t channel) {
    if (!channel) return false;
    if (!gChannelIsPlaying) return true;
    unsigned char playing = 0;
    if (gChannelIsPlaying(reinterpret_cast<void*>(channel), &playing) != 0) return false;
    return playing != 0;
}

void FmodAudio::stop(std::uint64_t channel) {
    if (channel && gChannelStop) gChannelStop(reinterpret_cast<void*>(channel));
}

void FmodAudio::clearSoundCache() {
    if (gReleaseSound) {
        for (auto& [key, sound] : soundCache_) {
            if (sound) gReleaseSound(sound);
        }
    }
    soundCache_.clear();
    outputGroup_ = nullptr;
}

void FmodAudio::shutdown() {
    createHook_.reset();
    initHook_.reset();
    updateHook_.reset();
    std::lock_guard<std::mutex> lock(mutex_);
    clearSoundCache();
    system_.store(nullptr, std::memory_order_release);
    handle_ = nullptr;
}

} // namespace as6
