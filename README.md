# Dummy Classes

A plugin for [RLMM Toolkit](https://github.com/RocketLeagueMapmaking/RLMM-Toolkit) that makes UDK know Rocket
League's classes. It writes "dummy classes": UnrealScript files with the game's classes, variables, types, default
values and function signatures, but no code.

It is a C++ version of [dummygen](https://github.com/spencerarrasmith/dummygen), and writes the same files.

## Use

1. Choose the folder with the six Core UPKs: `AkAudio`, `Core`, `Engine`, `GFxUI`, `ProjectX` and `TAGame`. They have
   to be decrypted and decompressed already, for example with
   [RLUPKTool](https://github.com/spencerarrasmith/RLMM-Toolkit-RLUPKTool). The tab shows for each of them if it is
   ready, still encrypted, still compressed, not readable or missing.
2. Choose which classes you want:

   | | |
   |---|---|
   | **Base** | The classes of [RL-Dummy-Classes](https://github.com/RocketLeagueMapmaking/RL-Dummy-Classes) |
   | **Recommended** | Updated and improved classes |
   | **Full** | All of the game's classes |
   | **Custom** | Your own checklist, a `.csv` file. **New** saves the set of Recommended, for you to edit. Any mark in the column `Extraneous` leaves out the class in the column `Class` |

   Classes that others are based on are always written, because UDK cannot compile the others without them.
3. Choose an output folder and the UDK folder, and press **Generate**. The compiled scripts of UDK determine which
   classes are missing. This does not change anything in UDK.
4. Close UDK, and press **Install**. This copies the classes to UDK's `Development\Src`, and adds `AKAudio`, `ProjectX`
   and `TAGame` to `EditPackages` in `DefaultEngine.ini`.
5. Press **Rebuild UDK**. This compiles all of its scripts, with `UDK.com make -full -auto`. The log
   (**File > View Log**) has the errors and warnings. Two warnings are normal if UDK had RL-Dummy-Classes before:
   `SilhouetteComponent` and `StaticEmitterCollectionActor` are from those.

The tab also shows which classes UDK has:

| | How the plugin knows |
|---|---|
| Made by this plugin | From `DummyClasses.json`, which is saved with the classes. It has the set, the version of the plugin, the date, and the hash of each file, so the plugin can tell what was changed since then, and what the output folder has in addition |
| RL-Dummy-Classes | It has no version numbers, so the plugin looks for classes that were new at some point, and shows the month |
| [dummygen](https://github.com/spencerarrasmith/dummygen) | From the first line of the files |

**Install** never replaces a file of UDK itself. Hand-made classes, those of the Python version and files that you have
changed are moved to a new folder in `Development\DummyClassesBackup`, together with the old `DefaultEngine.ini`. Classes
of your own that you have added to `TAGame` afterwards stay where they are.

Comments and the icons in the editor come from older dummy classes, because the game's packages have neither. The plugin
takes them from UDK's compiled scripts, or from the backup if there is one. Without them, objects such as boost pads
cannot be seen in the editor, so start with a UDK that was compiled with RL-Dummy-Classes. Do not run UDK_RL_Setup again
afterwards, because it puts the old classes back.

`report.txt` in the output folder names everything that was left out, and why. If something could not be read, that is
in there as well. It usually means that an update of the game has changed the format of its packages.

UDK should be set up for Rocket League, for example with
[UDK_RL_Setup](https://github.com/RocketLeagueMapmaking/UDK_RL_Setup): of `Core`, `Engine` and `GFxUI`, only what the
other packages need is written.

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
  | `PackageCheck` | Whether a package is decrypted and decompressed |
  | `Script` | Classes, structs, enums, constants, variables, functions |
  | `World` and `Value` | Several packages together, and default values |
  | `Target` | What UDK has, and what has to be added to it |
  | `Writer` | Writes UnrealScript |

- `src/DummyClassesWidget.cpp` is the tab.
- `src/ClassSets.cpp` has the sets of classes, and `lists` which classes are in them. `recommended.csv` is the
  `game_classes.csv` of dummygen.
- `src/CorePackages.cpp` looks for the game's packages, and checks them.
- `src/UdkFolder.cpp` knows where UDK has what, and installs the classes. `src/EngineIni.cpp` changes
  `DefaultEngine.ini`.
- `include/Progress.hpp` is how work in the background reports its progress.
- `src/UdkBuild.cpp` rebuilds UDK, and reads its output.
- `src/GeneratedClasses.cpp` saves the generated classes, and `src/ClassRecord.cpp` what is known about them.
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
