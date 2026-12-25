# AmbientSounds 6 Bedrock Port

Native port of [CreativeMD/AmbientSounds](https://github.com/CreativeMD/AmbientSounds) for **Minecraft Bedrock 1.26.62.1** on Android, targeting **LeviLauncher 1.7.3**.

This repository contains a native Levi native-mod bridge and the original AmbientSounds 6 resource set. It does not include Minecraft, LeviLauncher, FMOD, or the target `libminecraftpe.so` binaries.

## What is included

- AmbientSounds 6 JSON-driven regions, dimensions, categories, block groups, features, air-pocket analysis, and sound collections.
- 121 original `.ogg` sound files and the original project icon.
- A native Bedrock bridge for local-player ticks, world/time/weather reads, biome sampling, block reads, and nearby entities.
- FMOD 2D looping audio with fades, transitions, random offsets, pitch, and volume controls.
- Levi Mod Menu V2 settings for master volume and mute.
- ARM64 build workflow and release packaging script.

## Supported target

- Minecraft Bedrock: **1.26.62.1**
- Android: **arm64-v8a**
- LeviLauncher: **1.7.3**

Other Minecraft versions, Android ABIs, and launchers are not supported by this build.

## Build

The release workflow builds with the Android NDK and uploads `ambientsounds-6.4.1-bedrock-1.26.62.1.levipack` as a workflow artifact. GitHub wraps the artifact download in a `.zip`; the downloaded zip contains the `.levipack`, which contains:

```text
ambientsounds/
  manifest.json
  libambientsounds.so
  icon.png
  assets/ambientsounds/
  config.txt (created on first launch)
```

Install the `ambientsounds` folder into the LeviLauncher native mod directory. The mod manifest points to `libambientsounds.so`; keep the `assets/ambientsounds` directory beside the library.

The project uses a pinned `preloader-android` submodule for the Levi lifecycle, hook, memory-signature, and Mod Menu APIs.

## Runtime notes

- The bridge resolves the target `1.26.62.1` signatures at load time. It does not use the target's symbol table.
- If a required hook or signature cannot be resolved, the mod exits initialization rather than patching an unrelated function.
- Weather, light, and temperature reads have conservative fallbacks when their optional target functions are unavailable.
- Sound selection, aiming, fading, transitions, pause, and mute behavior are implemented natively and do not call Minecraft's Java-style sound event API.
- The engine is configured for 2D ambience; positional attenuation is intentionally not used.

## Development

Host-side engine tests use only the engine sources and a mock audio backend:

```sh
cmake -S . -B build -DAS6_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Android builds require the Android NDK and are run by `.github/workflows/android.yml`.

## Validation status

The repository is built and tested against the supplied 1.26.62.1 library signatures in CI. Real-device validation on LeviLauncher 1.7.3 is still required before treating the release as device-verified.

## License

The original AmbientSounds project is licensed under the GNU Lesser General Public License v3.0 or later. This port retains the original LGPL-3.0 text in `LICENSE` and attributes the original project and authors.

The `preloader-android` dependency is included as a pinned Git submodule under its own license. The target Minecraft and FMOD libraries are not redistributed here.
