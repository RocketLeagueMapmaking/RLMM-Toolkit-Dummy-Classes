# Dummy Classes

A plugin for [RLMM Toolkit](https://github.com/RocketLeagueMapmaking/RLMM-Toolkit) that makes UDK know Rocket
League's classes. It writes "dummy classes": UnrealScript files with the game's classes, variables, types, default
values and function signatures, but no code.

It is a C++ version of [dummygen](https://github.com/spencerarrasmith/dummygen), and writes the same files.

## Code

- `core` has everything about packages and UnrealScript. It does not use Qt, so other tools can use it as well:

  ```cmake
  add_subdirectory(core)
  target_link_libraries(MyTool PRIVATE DummyGenCore)
  ```

  | File | |
  |---|---|
  | `Generator` | Puts everything together, and writes the report |
  | `ClassFilter` | The list of classes to leave out |
  | `Package` | Tables of a package: names, imports, exports |
  | `Script` | Classes, structs, enums, constants, variables, functions |
  | `World` and `Value` | Several packages together, and default values |
  | `Target` | What UDK has, and what has to be added to it |
  | `Writer` | Writes UnrealScript |

- `src/DummyClassesWidget.cpp` is the tab.
- `include/PluginManifest.hpp` has the plugin's name, author and so on. The build takes the version from the
  release's tag.
- `src/DummyClasses.cpp` is what the toolkit loads.

Do not change `RLMMInterface.hpp`. It has to match the one in RLMM Toolkit.

## Build

With Docker in Windows containers mode, in PowerShell:

```powershell
# Once, or when the Dockerfile changes (downloads several GB)
docker build -t rlmm-plugin-build -m 4g docker

# Every build
docker run --rm -m 4g -v "${PWD}:C:\src" rlmm-plugin-build
```

Copy the DLL from `dist` to a `plugins` folder next to `RLMMToolkit.exe`, and start the toolkit.

Without Docker, you need CMake 4.2, Visual Studio 2026's C++ tools and Qt. Set `CMAKE_PREFIX_PATH`
to your Qt folder, such as `C:\Qt\6.10.2\msvc2022_64`, and run:

```powershell
cmake -B build
cmake --build build --config Release
cmake --install build --config Release --prefix dist
```

Qt refuses to load a plugin that was built with a newer minor version than the toolkit, which uses
6.10. It also refuses a debug plugin in a release toolkit.

## Release

Push a tag such as `1.0.0`. GitHub Actions builds the plugin and attaches a zip to a new release.
