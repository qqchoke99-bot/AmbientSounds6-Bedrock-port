#include <as6/Engine.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

class MockAudio final : public as6::AudioBackend {
public:
    std::uint64_t next = 1;
    int starts = 0;
    int updates = 0;
    int stops = 0;
    std::vector<std::string> startedFiles;

    std::uint64_t play(const std::string& path, bool loop, float volume, float pitch, bool randomOffset) override {
        (void)loop;
        (void)volume;
        (void)pitch;
        (void)randomOffset;
        ++starts;
        startedFiles.push_back(path);
        return next++;
    }

    void update(std::uint64_t, float, float) override { ++updates; }
    bool isPlaying(std::uint64_t) override { return true; }
    void stop(std::uint64_t) override { ++stops; }
};

class MockWorld final : public as6::World {
public:
    as6::BlockSample block(int, int y, int) override {
        // Air at/above the player, grass ground below, so the air-pocket scan
        // finds the "grass" feature and the plains region (a general region)
        // matches in the overworld.
        if (y >= 64) return {"minecraft:air", false, false, false};
        return {"minecraft:grass_block", true, false, false};
    }

    std::string biome(int, int, int) override { return "minecraft:plains"; }
    double biomeTemperature(int, int, int) override { return 0.8; }
    int light(int, int, int) override { return 12; }
    std::string dimensionId() override { return "minecraft:overworld"; }
    int timeOfDay() override { return 1000; }
    bool raining() override { return false; }
    bool thundering() override { return false; }
    bool rainingAt(int, int, int) override { return false; }

    std::vector<as6::EntitySample> nearbyEntities(as6::Vec3) override {
        as6::EntitySample warden;
        warden.type = "minecraft:warden";
        warden.position = {5, 64, 5};
        warden.distance = 5;
        return {warden};
    }
};

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::filesystem::path root = argc > 1 ? argv[1] : "assets/ambientsounds";
        MockAudio audio;
        as6::Engine engine(root, audio);
        require(engine.load(), "AmbientSounds resources failed to load");
        require(engine.regionCount() > 0, "No general regions loaded");
        require(engine.dimensionCount() > 0, "No dimensions loaded");
        require(engine.categoryCount() > 0, "No categories loaded");
        require(!engine.environment().dimensionId.empty(), "Dimension was not resolved");

        MockWorld world;
        engine.update(world, {0, 64, 0}, 65.62f);
        require(engine.environment().biomeTypeVolumes.size() > 0, "Biome type volumes were not populated");
        require(std::isfinite(engine.environment().averageHeight), "Average height is not finite");
        require(std::isfinite(engine.environment().airPocket.air), "Air analysis is not finite");
        require(engine.activeSoundCount() <= static_cast<std::size_t>(engine.config().maxActiveSounds), "Active sound limit was exceeded");

        engine.setVolume(0.0);
        engine.update(world, {0, 64, 0}, 65.62f);
        engine.setVolume(1.0);
        engine.setMuted(true);
        engine.update(world, {0, 64, 0}, 65.62f);
        engine.setMuted(false);
        engine.update(world, {0, 64, 0}, 65.62f);
        engine.reset();

        require(engine.regionCount() > 0, "Regions disappeared after reset");
        require(engine.dimensionCount() > 0, "Dimensions disappeared after reset");
        require(audio.starts > 0, "No sounds were started");
        require(audio.updates > 0, "No sounds were updated");

        std::cout << "AmbientSounds engine test passed: regions=" << engine.regionCount()
                  << " dimensions=" << engine.dimensionCount()
                  << " categories=" << engine.categoryCount()
                  << " starts=" << audio.starts
                  << " updates=" << audio.updates << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Engine test failed: " << error.what() << '\n';
        return 1;
    }
}
