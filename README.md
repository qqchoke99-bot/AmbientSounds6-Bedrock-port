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

## Project layout

- `src/main.cpp` — Levi lifecycle entry point (`PL_REGISTER_MOD`).
- `src/as6/Runtime.cpp` — `load` / `enable` / `disable` / `unload`, config, and Mod Menu.
- `src/as6/Bedrock.cpp` — signature resolution, executable-mapping validation, and game hooks.
- `src/as6/Audio.cpp` — FMOD backend.
- `src/as6/Engine.cpp` — JSON-driven ambience engine.
- `assets/ambientsounds/` — original AmbientSounds 6 resources.
- `scripts/package_mod.py` — builds the root-level `.levipack` layout and generates `manifest.json` from `src/as6/Version.hpp`.
- `tests/EngineTest.cpp` — host C++20 engine test.

## Build

Use **Android NDK r28c (`28.2.13676358`)** (matching LeviLauncher's bundled `libc++_shared.so`; NDK r29/r30 `c++_shared` introduces `std::__ndk1::__hash_memory`, which is missing in older runtime `libc++_shared.so` builds):

```bash
cmake -S . -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release \
  -DAS6_BUILD_TESTS=OFF
cmake --build build-android --target ambientsounds -j
```

Output artifacts are generated in `build-android/`:

- `libambientsounds.so`
- `ambientsounds.levipack`

The `.levipack` has a root-level layout, matching LeviLauncher's native-mod convention:

```text
manifest.json
libambientsounds.so
icon.png
resources/ambientsounds/...
```

GitHub Actions automatically runs the host CMake/CTest suite and builds the `.levipack` using the GitHub-hosted Android NDK r28/r27 on push/PR via `.github/workflows/android.yml`.

## Runtime notes

- The bridge resolves target `1.26.62.1` signatures at load time. It does not use the target's symbol table.
- `libminecraftpe.so` is not mapped as one contiguous ELF image: the read-only file mapping and the executable text mapping live at different addresses. Fallback offsets are therefore added to the **executable** mapping base, never to the first mapping. Every signature result is validated against `/proc/self/maps` before it is handed to `pl::memory::hook`; a non-executable hit is discarded instead of crashing the preloader's GlossHook.
- If a required hook or signature cannot be resolved, the mod logs the failure and skips that hook rather than patching an unrelated function.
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

The `preloader-android` dependency is fetched by CMake under its own license. The target Minecraft and FMOD libraries are not redistributed here.
