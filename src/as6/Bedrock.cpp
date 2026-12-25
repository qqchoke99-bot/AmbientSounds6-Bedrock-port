#include "as6/Bedrock.hpp"

#include <pl/Logger.hpp>
#include <pl/memory/Signature.hpp>

#include <algorithm>
#include <cmath>

#include <cstdio>
#include <cstring>
#include <limits>
#include <type_traits>
#include <vector>

namespace as6 {
namespace {

struct RawBlockPos {
    int x;
    int y;
    int z;
};

namespace Off {
constexpr std::size_t Actor_mEntityContext = 0x8;
constexpr std::size_t Actor_mCategories = 0x220;
constexpr std::size_t Actor_mStateVectorComponent = 0x228;
constexpr std::size_t Actor_mDimension = 0x1E0;
constexpr std::size_t Actor_mLevel = 0x1F0;
constexpr std::size_t Level_mActorManager = 0x478;
constexpr std::size_t Dimension_mBlockSource = 208;
constexpr std::size_t Dimension_mWeather = 0x1B8;
constexpr std::size_t Biome_mHash = 400;
constexpr std::size_t Block_mBlockType = 0x68;
constexpr std::size_t Block_mIsSolidBlocking = 0x71;
constexpr std::size_t BlockType_mNameInfo = 0x88;
constexpr std::size_t NameInfo_mFullName = 0x40;
constexpr std::size_t HashedString_mString = 0x8;
} // namespace Off

namespace Hash {
constexpr std::uint32_t ActorDefinitionIdentifierComponent = 0xdeb6534f;
} // namespace Hash

using FnNormalTick = void (*)(void*);
using FnClientInstanceUpdate = bool (*)(void*, bool, bool);
using FnClientGetLocalPlayer = void* (*)(void*);
using FnLevelInit = bool (*)(void* level, const void* levelName, void* levelSettings,
                             void* experiments, const void* levelId,
                             void* biomeOptLo, void* biomeOptHi);
using FnLevelDtor = void* (*)(void*);
using FnTime = int (*)(void*);
using FnWeatherIsRaining = bool (*)(void*);
using FnWeatherGetRainLevel = float (*)(void*, float);
using FnWeatherIsLightning = bool (*)(void*);
using FnBlockSourceGetBlock = const void* (*)(void*, const RawBlockPos&);
using FnBlockSourceGetBiome = void* (*)(void*, const RawBlockPos*);
using FnBlockSourceGetDimensionId = int (*)(void*);
using FnBlockSourceGetBrightness = int (*)(void*, const RawBlockPos&);
using FnBiomeGetTemperature = float (*)(void*, const RawBlockPos&);
using FnActorManagerList = std::vector<void*> (*)(void*);

FnNormalTick gOrigNormalTick = nullptr;
FnClientInstanceUpdate gOrigClientUpdate = nullptr;
FnLevelInit gOrigLevelInit = nullptr;
FnLevelDtor gOrigLevelDtor = nullptr;

// Android 14+ uses ARM MTE/PAC pointer tags in the top bits (the game's
// pointers look like 0xb400006f1fd3a0a0). The tag is not part of the address:
// strip it before any dereference, /proc/self/maps lookup, or pointer compare.
inline std::uintptr_t untagValue(const void* pointer) {
    return reinterpret_cast<std::uintptr_t>(pointer) & 0x00FFFFFFFFFFFFFFULL;
}

inline void* untag(void* pointer) {
    return reinterpret_cast<void*>(untagValue(pointer));
}

template <typename T>
T readMem(const void* base, std::size_t offset) {
    T value{};
    if (!base) return value;
    std::memcpy(&value, reinterpret_cast<const std::byte*>(untagValue(base)) + offset, sizeof(T));
    if constexpr (std::is_pointer_v<T>) {
        value = reinterpret_cast<T>(untagValue(value));
    }
    return value;
}

std::string readStringAt(const void* address) {
    if (!address) return {};
    try {
        return *reinterpret_cast<const std::string*>(untagValue(address));
    } catch (...) {
        return {};
    }
}

const void* enttFindStorage(const void* entityContext, std::uint32_t typeHash) {
    if (!entityContext) return nullptr;
    const void* registry = readMem<const void*>(entityContext, 0x8);
    if (!registry) return nullptr;
    const auto bucketBegin = readMem<std::uintptr_t>(registry, 0x38);
    const auto bucketEnd = readMem<std::uintptr_t>(registry, 0x40);
    if (!bucketBegin || bucketEnd <= bucketBegin) return nullptr;
    const std::size_t bucketCount = (bucketEnd - bucketBegin) / sizeof(std::size_t);
    if (bucketCount == 0 || (bucketCount & (bucketCount - 1)) != 0) return nullptr;
    const std::size_t bucketIndex = static_cast<std::size_t>(typeHash) & (bucketCount - 1);
    std::size_t nodeIndex = *reinterpret_cast<const std::size_t*>(bucketBegin + bucketIndex * sizeof(std::size_t));
    const auto nodesBase = readMem<std::uintptr_t>(registry, 0x50);
    const auto nodesEnd = readMem<std::uintptr_t>(registry, 0x58);
    if (!nodesBase) return nullptr;
    int safety = 0;
    while (nodeIndex != static_cast<std::size_t>(-1) && safety++ < 64) {
        const std::uintptr_t node = nodesBase + (nodeIndex << 5);
        if (node == nodesEnd) break;
        const auto key = *reinterpret_cast<const std::uint32_t*>(node + 0x8);
        if (key == typeHash) return *reinterpret_cast<const void* const*>(node + 0x10);
        nodeIndex = *reinterpret_cast<const std::size_t*>(node);
    }
    return nullptr;
}

std::uint32_t enttFindDenseIndex(const void* storage, std::uint32_t entityId, bool& found) {
    found = false;
    if (!storage) return 0;
    const auto sparseBegin = readMem<std::uintptr_t>(storage, 0x8);
    const auto sparseEnd = readMem<std::uintptr_t>(storage, 0x10);
    if (!sparseBegin || sparseEnd <= sparseBegin) return 0;
    const std::size_t pageIndex = (entityId >> 11) & 0x7F;
    const std::size_t pageCount = (sparseEnd - sparseBegin) / sizeof(void*);
    if (pageIndex >= pageCount) return 0;
    const auto page = *reinterpret_cast<const std::uintptr_t*>(sparseBegin + pageIndex * sizeof(void*));
    if (!page) return 0;
    const std::size_t slot = entityId & 0x7FF;
    const auto dense = *reinterpret_cast<const std::uint32_t*>(page + slot * sizeof(std::uint32_t));
    if (((dense ^ entityId) & 0xFFFC0000u) != 0 || (dense & 0x3FFFFu) >= 0x3FFFEu) return 0;
    found = true;
    return dense & 0x3FFFFu;
}

const void* enttGetComponentPtr(const void* entityContext, std::uint32_t typeHash, std::size_t stride) {
    if (!entityContext) return nullptr;
    const std::uint32_t entityId = readMem<std::uint32_t>(entityContext, 0x10);
    const void* storage = enttFindStorage(entityContext, typeHash);
    bool found = false;
    const std::uint32_t denseIndex = enttFindDenseIndex(storage, entityId, found);
    if (!found) return nullptr;
    const auto packedPages = readMem<std::uintptr_t>(storage, 0x50);
    const auto packedEnd = readMem<std::uintptr_t>(storage, 0x58);
    if (!packedPages || packedEnd <= packedPages) return nullptr;
    const std::size_t pageIndex = (denseIndex >> 7) & 0x7FF;
    const std::size_t pageCount = (packedEnd - packedPages) / sizeof(void*);
    if (pageIndex >= pageCount) return nullptr;
    const auto page = *reinterpret_cast<const std::uintptr_t*>(packedPages + pageIndex * sizeof(void*));
    if (!page) return nullptr;
    const std::size_t elementIndex = denseIndex & 0x7F;
    return reinterpret_cast<const void*>(page + elementIndex * stride);
}

std::string readActorType(void* actor) {
    if (!actor) return "minecraft:unknown";
    const void* context = reinterpret_cast<const std::byte*>(actor) + Off::Actor_mEntityContext;
    const void* definition = enttGetComponentPtr(context, Hash::ActorDefinitionIdentifierComponent, 0x88);
    if (!definition) return "minecraft:unknown";
    const auto* bytes = reinterpret_cast<const std::byte*>(definition);
    std::string type = readStringAt(bytes + 0x68);
    if (type.empty()) type = readStringAt(bytes + 0x48);
    return type.empty() ? "minecraft:unknown" : type;
}

Vec3 readActorPosition(void* actor) {
    Vec3 result{};
    if (!actor) return result;
    const void* state = readMem<const void*>(actor, Off::Actor_mStateVectorComponent);
    if (state) result = readMem<Vec3>(state, 0);
    return result;
}

void hookNormalTick(void* actor) {
    if (gOrigNormalTick) gOrigNormalTick(actor);
    BedrockBridge::get().handleActor(untag(actor));
}

bool hookClientInstanceUpdate(void* client, bool a2, bool a3) {
    BedrockBridge::get().clientInstance_.store(client, std::memory_order_release);
    return gOrigClientUpdate ? gOrigClientUpdate(client, a2, a3) : false;
}

bool hookLevelInit(void* level, const void* levelName, void* levelSettings,
                   void* experiments, const void* levelId,
                   void* biomeOptLo, void* biomeOptHi) {
    const bool ok = gOrigLevelInit
                        ? gOrigLevelInit(level, levelName, levelSettings, experiments,
                                         levelId, biomeOptLo, biomeOptHi)
                        : false;
    if (ok) {
        BedrockBridge::get().handleLevelInit(level);
    }
    return ok;
}

void* hookLevelDtor(void* level) {
    void* result = gOrigLevelDtor ? gOrigLevelDtor(level) : level;
    if (untag(BedrockBridge::get().currentLevel_.load(std::memory_order_acquire)) == untag(level)) {
        BedrockBridge::get().currentLevel_.store(nullptr, std::memory_order_release);
        BedrockBridge::get().resetEngine();
    }
    return result;
}

struct MapRegion {
    std::uintptr_t start = 0;
    std::uintptr_t end = 0;
    bool executable = false;
};

// libminecraftpe.so is not mapped as one contiguous ELF image: the read-only
// file mapping and the executable text mapping live at different addresses.
// Adding a verified offset to the first (read-only) mapping lands in data, and
// handing that address to pl::memory::hook makes the preloader's GlossHook
// dereference an invalid xdl_info_t (SIGSEGV at offset 0x58). Always resolve
// against the executable mapping instead.
std::vector<MapRegion> moduleRegions(const char* name) {
    std::vector<MapRegion> regions;
    FILE* maps = std::fopen("/proc/self/maps", "r");
    if (!maps) return regions;
    char line[1024];
    while (std::fgets(line, sizeof(line), maps)) {
        if (!std::strstr(line, name)) continue;
        std::uintptr_t start = 0;
        std::uintptr_t end = 0;
        char perms[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s", &start, &end, perms) != 3) continue;
        if (end <= start) continue;
        regions.push_back(MapRegion{start, end, std::strchr(perms, 'x') != nullptr});
    }
    std::fclose(maps);
    return regions;
}

std::uintptr_t moduleTextBase(const char* name) {
    for (const auto& region : moduleRegions(name)) {
        if (region.executable) return region.start;
    }
    return 0;
}

bool isExecutableAddress(std::uintptr_t address) {
    address &= 0x00FFFFFFFFFFFFFFULL;
    if (!address) return false;
    for (const auto& region : moduleRegions("libminecraftpe.so")) {
        if (region.executable && address >= region.start && address < region.end) return true;
    }
    return false;
}

// Captured game objects can go stale across level transitions. Check that a
// pointer still covers a readable mapping before dereferencing it or handing
// it to a game function; otherwise a freed ClientInstance/Actor crashes the
// whole process on the first tick of the new world.
bool isReadableAddress(const void* address, std::size_t size = 1) {
    if (!address) return false;
    const auto start = untagValue(address);
    const auto end = start + size;
    FILE* maps = std::fopen("/proc/self/maps", "r");
    if (!maps) return false;
    char line[1024];
    bool readable = false;
    while (std::fgets(line, sizeof(line), maps)) {
        std::uintptr_t regionStart = 0;
        std::uintptr_t regionEnd = 0;
        char perms[8] = {};
        if (std::sscanf(line, "%lx-%lx %7s", &regionStart, &regionEnd, perms) != 3) continue;
        if (perms[0] != 'r') continue;
        if (start >= regionStart && end <= regionEnd) {
            readable = true;
            break;
        }
    }
    std::fclose(maps);
    return readable;
}

} // namespace

bool BedrockSignatures::resolveAll() {
    static constexpr const char* kModule = "libminecraftpe.so";
    static const std::string normalTickSig =
        "? ? ? FC ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? D1 54 D0 3B D5 F3 03 00 AA ? ? ? F9 ? ? ? F8 ? ? ? 39";
    static const std::string clientUpdateSig =
        "? ? ? FC ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? D1 59 D0 3B D5 ? ? ? 52 F5 03 02 2A";
    static const std::string localPlayerSig =
        "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? 91 53 D0 3B D5 E8 03 00 AA ? ? ? 91 ? ? ? F9 ? ? ? 91 ? ? ? F8 ? ? ? ? ? ? ? 91 ? ? ? ? ? ? ? 36 ? ? ? 91 ? ? ? 52 ? ? ? ? ? ? ? ? E0 03 1F AA ? ? ? F9 ? ? ? F8 1F 01 09 EB ? ? ? 54 ? ? ? A9 ? ? ? F9 ? ? ? 91 C0 03 5F D6 ? ? ? ? C0 03 5F D6";
    static const std::string levelInitSig =
        "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 ? ? ? A9 5C D0 3B D5 ? ? ? ? ? ? ? 91";
    static const std::string levelDtorSig =
        "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 ? ? ? ? ? ? ? 91 ? ? ? F9 F3 03 00 AA ? ? ? 91";
    static const std::string timeSig =
        "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? 91 55 D0 3B D5 ? ? ? F9 ? ? ? F8 ? ? ? F9 ? ? ? F9 00 01 3F D6 ? ? ? F9";
    static const std::string weatherRainingSig =
        "? ? ? 52 ? ? ? F9 00 01 22 1E ? ? ? 39 ? ? ? 34 ? ? ? 2D 42 38 21 1E 40 08 20 1E 20 28 20 1E ? ? ? 52 ? ? ? 72 01 01 27 1E 10 20 21 1E E0 D7 9F 1A";
    static const std::string weatherRainLevelSig =
        "? ? ? F9 ? ? ? 39 ? ? ? 34 ? ? ? 2D 42 38 21 1E 40 08 20 1E 20 28 20 1E C0 03 5F D6 00 E4 00 2F C0 03 5F D6 ? ? ? BD";
    static const std::string weatherLightningSig =
        "? ? ? F9 ? ? ? 39 ? ? ? 34 ? ? ? 2D ? ? ? 52 ? ? ? 2D 04 01 22 1E ? ? ? 52";
    static const std::string biomeSig =
        "? ? ? D1 ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? 91 55 D0 3B D5 F3 03 00 AA F4 03 01 AA ? ? ? F9 ? ? ? F9 ? ? ? F9 ? ? ? F9 00 01 3F D6";
    static const std::string blockSig =
        "? ? ? D1 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 56 D0 3B D5 ? ? ? F9 ? ? ? F9 ? ? ? B9 ? ? ? 79 1F 01 09 6B ? ? ? 54 ? ? ? 79 F3 03 00 AA 1F 01 09 6B ? ? ? 54 E0 03 00 91";
    static const std::string dimensionIdSig =
        "? ? ? F9 ? ? ? F9 ? ? ? F9 20 00 1F D6 ? ? ? F9 C0 03 5F D6 ? ? ? A9 ? ? ? F9 ? ? ? A9 FD 03 00 91";
    static const std::string brightnessSig =
        "? ? ? A9 ? ? ? F9 ? ? ? A9 FD 03 00 91 F3 03 00 AA ? ? ? F9 F4 03 01 AA ? ? ? F9 ? ? ? F9 00 01 3F D6 ? ? ? F9 F5 03 00 AA";
    static const std::string biomeTemperatureSig =
        "? ? ? D1 ? ? ? 6D ? ? ? A9 ? ? ? F9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? 91 57 D0 3B D5 F6 03 00 AA";
    static const std::string actorListSig =
        "? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 ? ? ? A9 FD 03 00 91 ? ? ? F9 ? ? ? A9 ? ? ? F9 ? ? ? B4 F4 03 00 AA";

    const std::vector<std::string> signatures{
        normalTickSig, clientUpdateSig, localPlayerSig, levelInitSig, levelDtorSig, timeSig,
        weatherRainingSig, weatherRainLevelSig, weatherLightningSig, biomeSig, blockSig,
        dimensionIdSig, brightnessSig, biomeTemperatureSig, actorListSig};
    auto resolved = pl::memory::resolveSignatures(signatures, kModule);
    auto get = [&](const std::string& signature) -> std::uintptr_t {
        const auto it = resolved.find(signature);
        return it == resolved.end() ? 0 : it->second;
    };

    auto& logger = pl::log::Logger::getOrCreate("AmbientSounds");
    const auto textBase = moduleTextBase(kModule);
    logger.info("libminecraftpe.so executable base = {}", textBase);

    // A pattern can false-positive inside the read-only file mapping. Only
    // accept addresses that land in an executable mapping; otherwise the
    // preloader's GlossHook dereferences an invalid xdl_info_t and crashes.
    auto accept = [&](std::uintptr_t address, const char* name) -> std::uintptr_t {
        if (address && !isExecutableAddress(address)) {
            logger.warn("{} resolved to non-executable address {:x}; ignoring", name, address);
            return 0;
        }
        return address;
    };
    auto fallback = [&](std::uintptr_t value, std::uintptr_t offset, const char* name) -> std::uintptr_t {
        if (value == 0 && textBase != 0) {
            const std::uintptr_t candidate = textBase + offset;
            if (isExecutableAddress(candidate)) {
                logger.info("{} fallback textBase+0x{:x} = {:x}", name, offset, candidate);
                return candidate;
            }
            logger.warn("{} fallback 0x{:x} is not executable; skipping", name, offset);
        }
        return value;
    };

    normalTick = accept(get(normalTickSig), "normalTick");
    clientInstanceUpdate = accept(get(clientUpdateSig), "clientInstanceUpdate");
    clientInstanceGetLocalPlayer = accept(get(localPlayerSig), "clientInstanceGetLocalPlayer");
    levelInit = accept(get(levelInitSig), "levelInit");
    levelDtor = accept(get(levelDtorSig), "levelDtor");
    time = accept(get(timeSig), "time");
    weatherIsRaining = accept(get(weatherRainingSig), "weatherIsRaining");
    weatherGetRainLevel = accept(get(weatherRainLevelSig), "weatherGetRainLevel");
    weatherIsLightning = accept(get(weatherLightningSig), "weatherIsLightning");
    blockSourceGetBiome = accept(get(biomeSig), "blockSourceGetBiome");
    blockSourceGetBlock = accept(get(blockSig), "blockSourceGetBlock");
    blockSourceGetDimensionId = accept(get(dimensionIdSig), "blockSourceGetDimensionId");
    blockSourceGetBrightness = accept(get(brightnessSig), "blockSourceGetBrightness");
    biomeGetTemperature = accept(get(biomeTemperatureSig), "biomeGetTemperature");
    actorManagerList = accept(get(actorListSig), "actorManagerList");

    normalTick = fallback(normalTick, 0xaf5e7a0, "normalTick");
    clientInstanceUpdate = fallback(clientInstanceUpdate, 0x9b7b338, "clientInstanceUpdate");
    clientInstanceGetLocalPlayer = fallback(clientInstanceGetLocalPlayer, 0x9b7f6d0, "clientInstanceGetLocalPlayer");
    levelDtor = fallback(levelDtor, 0x10b0ad60, "levelDtor");
    time = fallback(time, 0x10b13b28, "time");
    weatherIsRaining = fallback(weatherIsRaining, 0x10aa0df4, "weatherIsRaining");
    weatherGetRainLevel = fallback(weatherGetRainLevel, 0x10aa0d64, "weatherGetRainLevel");
    weatherIsLightning = fallback(weatherIsLightning, 0x10aa0d9c, "weatherIsLightning");
    blockSourceGetBiome = fallback(blockSourceGetBiome, 0x1037b438, "blockSourceGetBiome");
    blockSourceGetBlock = fallback(blockSourceGetBlock, 0x10371934, "blockSourceGetBlock");
    blockSourceGetDimensionId = fallback(blockSourceGetDimensionId, 0x1036f230, "blockSourceGetDimensionId");
    blockSourceGetBrightness = fallback(blockSourceGetBrightness, 0x10373584, "blockSourceGetBrightness");
    biomeGetTemperature = fallback(biomeGetTemperature, 0x10aa0260, "biomeGetTemperature");
    actorManagerList = fallback(actorManagerList, 0x103b4e40, "actorManagerList");

    logger.info("resolved: normalTick={:x} clientInstanceUpdate={:x} localPlayer={:x} levelInit={:x} levelDtor={:x} "
                "time={:x} weatherRaining={:x} weatherRainLevel={:x} weatherLightning={:x} biome={:x} block={:x} "
                "dimensionId={:x} brightness={:x} biomeTemperature={:x} actorManagerList={:x}",
                normalTick, clientInstanceUpdate, clientInstanceGetLocalPlayer, levelInit, levelDtor, time,
                weatherIsRaining, weatherGetRainLevel, weatherIsLightning, blockSourceGetBiome,
                blockSourceGetBlock, blockSourceGetDimensionId, blockSourceGetBrightness,
                biomeGetTemperature, actorManagerList);

    return normalTick != 0 && clientInstanceUpdate != 0 && clientInstanceGetLocalPlayer != 0 &&
           blockSourceGetBlock != 0 && blockSourceGetBiome != 0;
}

BedrockWorld::BedrockWorld(void* player, void* level, void* dimension, void* blockSource, void* weather,
                           const BedrockSignatures& signatures)
    : player_(player), level_(level), dimension_(dimension), blockSource_(blockSource),
      weather_(weather), signatures_(signatures) {}

namespace {
int g_worldTraceCalls = 0;
void traceWorld(const char* name) {
    if (g_worldTraceCalls++ < 80) {
        pl::log::Logger::getOrCreate("AmbientSounds").info("world::{}", name);
    }
}
} // namespace

BlockSample BedrockWorld::block(int x, int y, int z) {
    BlockSample result;
    traceWorld("block");
    static int calls = 0;
    if (calls++ < 5) {
        pl::log::Logger::getOrCreate("AmbientSounds").info(
            "block({},{},{}) blockSource={} readable={} fn={:x}", x, y, z, blockSource_,
            blockSource_ && isReadableAddress(blockSource_, 0x100), signatures_.blockSourceGetBlock);
    }
    if (!blockSource_ || !signatures_.blockSourceGetBlock) return result;
    const RawBlockPos position{x, y, z};
    const void* block = reinterpret_cast<FnBlockSourceGetBlock>(signatures_.blockSourceGetBlock)(blockSource_, position);
    if (!block) return result;
    const void* blockType = readMem<const void*>(block, Off::Block_mBlockType);
    if (blockType) {
        const auto* name = reinterpret_cast<const std::string*>(
            reinterpret_cast<const std::byte*>(blockType) + Off::BlockType_mNameInfo +
            Off::NameInfo_mFullName + Off::HashedString_mString);
        result.id = readStringAt(name);
    }
    if (result.id.empty()) result.id = "minecraft:air";
    result.solid = readMem<std::uint8_t>(block, Off::Block_mIsSolidBlocking) != 0;
    const auto id = normalizeId(result.id);
    result.water = id == "water" || id == "flowing_water";
    result.leaves = id.find("leaves") != std::string::npos;
    return result;
}

std::string BedrockWorld::biome(int x, int y, int z) {
    traceWorld("biome");
    static int calls = 0;
    if (calls++ < 5) {
        pl::log::Logger::getOrCreate("AmbientSounds").info(
            "biome({},{},{}) blockSource={} readable={} fn={:x}", x, y, z, blockSource_,
            blockSource_ && isReadableAddress(blockSource_, 0x100), signatures_.blockSourceGetBiome);
    }
    if (!blockSource_ || !signatures_.blockSourceGetBiome) return "minecraft:plains";
    const RawBlockPos position{x, y, z};
    void* biome = reinterpret_cast<FnBlockSourceGetBiome>(signatures_.blockSourceGetBiome)(blockSource_, &position);
    if (!biome) return "minecraft:plains";
    const auto* name = reinterpret_cast<const std::string*>(
        reinterpret_cast<const std::byte*>(biome) + Off::Biome_mHash + 8);
    std::string result = readStringAt(name);
    return result.empty() ? "minecraft:plains" : result;
}

double BedrockWorld::biomeTemperature(int x, int y, int z) {
    traceWorld("biomeTemperature");
    // RE-verified: Biome::getTemperature takes THREE arguments (this, pos,
    // defaultTemperature); the old two-arg call passed a garbage x2 and crashed.
    // Derive the temperature from the biome id instead (safe, and sufficient for
    // the snow/desert ambience checks).
    const auto id = normalizeId(biome(x, y, z));
    if (id.find("desert") != std::string::npos || id.find("mesa") != std::string::npos) return 2.0;
    if (id.find("jungle") != std::string::npos) return 1.5;
    if (id.find("snow") != std::string::npos || id.find("ice") != std::string::npos || id.find("frozen") != std::string::npos) return -1.0;
    if (id.find("taiga") != std::string::npos) return 0.25;
    if (id.find("ocean") != std::string::npos) return 0.5;
    return 0.8;
}

int BedrockWorld::light(int x, int y, int z) {
    traceWorld("light");
    // RE-verified against 1.26.62.1: BlockSource::getBrightness(this, BlockPos&)
    // forwards to a vtable call and returns the light level. Safe to call for
    // sky/block-light cave detection.
    if (blockSource_ && signatures_.blockSourceGetBrightness) {
        const RawBlockPos position{x, y, z};
        const int value =
            reinterpret_cast<FnBlockSourceGetBrightness>(signatures_.blockSourceGetBrightness)(blockSource_, position);
        return std::clamp(value, 0, 15);
    }
    return 15;
}

std::string BedrockWorld::dimensionId() {
    traceWorld("dimensionId");
    // Derive the dimension from the biome id. blockSourceGetDimensionId has no
    // verified signature (PresenceFootsteps never calls it) and returned bogus
    // values, and the assets match unprefixed Java-style names ("nether",
    // "the_end", "overworld"). Bedrock biome ids encode the dimension.
    const Vec3 pos = readActorPosition(player_);
    const std::string biomeId = normalizeId(biome(static_cast<int>(std::floor(pos.x)),
                                                  static_cast<int>(std::floor(pos.y)),
                                                  static_cast<int>(std::floor(pos.z))));
    std::string result = "overworld";
    if (biomeId.rfind("nether", 0) == 0 || biomeId == "soul_sand_valley" || biomeId == "crimson_forest" ||
        biomeId == "warped_forest" || biomeId == "basalt_deltas") {
        result = "nether";
    } else if (biomeId.rfind("the_end", 0) == 0 || biomeId.rfind("end_", 0) == 0) {
        result = "the_end";
    }
    static int calls = 0;
    if (calls++ < 5) {
        pl::log::Logger::getOrCreate("AmbientSounds").info("dimension: biome={} -> {}", biomeId, result);
    }
    return result;
}

int BedrockWorld::timeOfDay() {
    traceWorld("timeOfDay");
    if (level_ && signatures_.time) {
        const int value = reinterpret_cast<FnTime>(signatures_.time)(level_);
        return std::clamp(value, 0, 23999);
    }
    return 1000;
}

bool BedrockWorld::raining() {
    traceWorld("raining");
    if (weather_ && signatures_.weatherIsRaining &&
        reinterpret_cast<FnWeatherIsRaining>(signatures_.weatherIsRaining)(weather_)) return true;
    if (weather_ && signatures_.weatherGetRainLevel &&
        reinterpret_cast<FnWeatherGetRainLevel>(signatures_.weatherGetRainLevel)(weather_, 1.0f) > 0.05f) return true;
    return false;
}

bool BedrockWorld::thundering() {
    traceWorld("thundering");
    return weather_ && signatures_.weatherIsLightning &&
           reinterpret_cast<FnWeatherIsLightning>(signatures_.weatherIsLightning)(weather_);
}

bool BedrockWorld::rainingAt(int x, int y, int z) {
    traceWorld("rainingAt");
    if (!raining()) return false;
    for (int dy = 1; dy <= 64; ++dy) {
        if (block(x, y + dy, z).solid) return false;
    }
    return true;
}

std::vector<EntitySample> BedrockWorld::nearbyEntities(Vec3 position) {
    traceWorld("nearbyEntities");
    std::vector<EntitySample> result;
    if (!level_ || !signatures_.actorManagerList) return result;
    void* manager = readMem<void*>(level_, Off::Level_mActorManager);
    if (!manager) return result;
    std::vector<void*> actors = reinterpret_cast<FnActorManagerList>(signatures_.actorManagerList)(manager);
    result.reserve(std::min<std::size_t>(actors.size(), 128));
    for (void* actor : actors) {
        if (!actor || actor == player_) continue;
        const auto categories = readMem<std::uint32_t>(actor, Off::Actor_mCategories);
        if ((categories & 2u) == 0 && (categories & 4u) == 0) continue;
        const Vec3 actorPosition = readActorPosition(actor);
        const float dx = actorPosition.x - position.x;
        const float dy = actorPosition.y - position.y;
        const float dz = actorPosition.z - position.z;
        const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (distance > 64.0) continue;
        EntitySample sample;
        sample.type = readActorType(actor);
        sample.position = actorPosition;
        sample.distance = distance;
        result.push_back(std::move(sample));
        if (result.size() >= 128) break;
    }
    return result;
}

BedrockBridge& BedrockBridge::get() {
    static BedrockBridge instance;
    return instance;
}

void BedrockBridge::handleLevelInit(void* level) {
    auto& logger = pl::log::Logger::getOrCreate("AmbientSounds");
    logger.info("level init: level={} (client instance cleared)", level);
    currentLevel_.store(untag(level), std::memory_order_release);
    clientInstance_.store(nullptr, std::memory_order_release);
    if (engine_) engine_->reset();
}

bool BedrockBridge::install(Engine& engine) {
    engine_ = &engine;
    if (!signatures_.resolveAll()) {
        engine_ = nullptr;
        return false;
    }
    auto& logger = pl::log::Logger::getOrCreate("AmbientSounds");

    if (signatures_.normalTick) {
        normalTickHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(signatures_.normalTick),
            reinterpret_cast<void*>(&hookNormalTick),
            reinterpret_cast<void**>(&gOrigNormalTick));
    }
    if (signatures_.clientInstanceUpdate) {
        clientUpdateHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(signatures_.clientInstanceUpdate),
            reinterpret_cast<void*>(&hookClientInstanceUpdate),
            reinterpret_cast<void**>(&gOrigClientUpdate));
    }
    if (signatures_.levelInit) {
        levelInitHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(signatures_.levelInit),
            reinterpret_cast<void*>(&hookLevelInit),
            reinterpret_cast<void**>(&gOrigLevelInit));
    }
    if (signatures_.levelDtor) {
        levelDtorHook_ = pl::memory::HookHandle(
            reinterpret_cast<void*>(signatures_.levelDtor),
            reinterpret_cast<void*>(&hookLevelDtor),
            reinterpret_cast<void**>(&gOrigLevelDtor));
    }

    logger.info("hook targets: normalTick={:x} clientInstanceUpdate={:x} levelInit={:x} levelDtor={:x}",
                signatures_.normalTick, signatures_.clientInstanceUpdate,
                signatures_.levelInit, signatures_.levelDtor);
    if (!normalTickHook_.installed()) logger.error("normalTick hook failed");
    if (!clientUpdateHook_.installed()) logger.error("clientInstanceUpdate hook failed");
    if (signatures_.levelInit && !levelInitHook_.installed()) logger.warn("levelInit hook failed");
    if (!normalTickHook_.installed() || !clientUpdateHook_.installed()) {
        uninstall();
        return false;
    }
    logger.info("AmbientSounds hooks installed");
    return true;
}

void BedrockBridge::uninstall() {
    levelDtorHook_.reset();
    levelInitHook_.reset();
    clientUpdateHook_.reset();
    normalTickHook_.reset();
    clientInstance_.store(nullptr, std::memory_order_release);
    currentLevel_.store(nullptr, std::memory_order_release);
    engine_ = nullptr;
    gOrigNormalTick = nullptr;
    gOrigClientUpdate = nullptr;
    gOrigLevelInit = nullptr;
    gOrigLevelDtor = nullptr;
}

void BedrockBridge::resetEngine() {
    if (engine_) engine_->reset();
}

void BedrockBridge::handleActor(void* actor) {
    static int calls = 0;
    auto& logger = pl::log::Logger::getOrCreate("AmbientSounds");
    if (++calls <= 5) logger.info("actor tick #{} actor={}", calls, actor);
    if (!actor || !engine_) return;
    void* client = clientInstance_.load(std::memory_order_acquire);
    if (!client) {
        if (calls <= 5) logger.warn("no client instance captured");
        return;
    }
    if (!isReadableAddress(client, 0x100)) {
        if (calls <= 5) logger.warn("client instance pointer is not readable: tagged={} untagged={:x}",
                                    client, untagValue(client));
        return;
    }
    if (calls <= 5) logger.info("client readable: tagged={} untagged={:x}", client, untagValue(client));
    if (!signatures_.clientInstanceGetLocalPlayer) {
        if (calls <= 5) logger.error("clientInstanceGetLocalPlayer unavailable");
        return;
    }
    void* localPlayer = reinterpret_cast<FnClientGetLocalPlayer>(signatures_.clientInstanceGetLocalPlayer)(client);
    if (untag(localPlayer) != actor) {
        if (calls <= 5) logger.info("actor is not local player: actor={} local={}", actor, localPlayer);
        return;
    }

    void* dimension = readMem<void*>(actor, Off::Actor_mDimension);
    if (!dimension) {
        if (calls <= 5) logger.warn("actor has no dimension");
        return;
    }
    void* blockSource = readMem<void*>(dimension, Off::Dimension_mBlockSource);
    if (!blockSource) {
        if (calls <= 5) logger.warn("dimension has no block source");
        return;
    }
    void* weather = readMem<void*>(dimension, Off::Dimension_mWeather);
    void* level = readMem<void*>(actor, Off::Actor_mLevel);
    if (level) {
        const void* previousLevel = currentLevel_.exchange(level, std::memory_order_acq_rel);
        if (previousLevel && previousLevel != level) {
            // Level transition without a Level::init hook: drop the old
            // ClientInstance and rebuild engine state instead of calling into
            // a freed object on the first tick of the new world.
            clientInstance_.store(nullptr, std::memory_order_release);
            if (engine_) engine_->reset();
            if (calls <= 5) logger.info("level changed {} -> {}; client instance cleared", previousLevel, level);
        }
    }
    BedrockWorld world(actor, level, dimension, blockSource, weather, signatures_);
    const Vec3 position = readActorPosition(actor);
    if (calls <= 5) logger.info("actor tick #{}: actor={} dimension={} blockSource={} weather={} level={} pos={},{},{}",
                                calls, actor, dimension, blockSource, weather, level,
                                position.x, position.y, position.z);
    engine_->update(world, position, position.y + 1.62f);
    if (calls <= 5) logger.info("engine update returned for actor tick #{} at {} {} {}", calls, position.x, position.y, position.z);
}

} // namespace as6
