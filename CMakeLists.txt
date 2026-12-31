cmake_minimum_required(VERSION 3.21)
project(DummyClasses LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# For PluginManifest.hpp. The release workflow sets it to the tag.
set(PLUGIN_VERSION "0.0.0-dev" CACHE STRING "Version of the plugin")

add_subdirectory(core)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# More modules, such as Network, go here and in target_link_libraries
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_library(DummyClasses MODULE
    include/ClassRecord.hpp
    include/ClassSets.hpp
    include/ClassTasks.hpp
    include/CoreDecryption.hpp
    include/CorePackages.hpp
    include/DummyClasses.hpp
    include/DummyClassesWidget.hpp
    include/EngineIni.hpp
    include/GeneratedClasses.hpp
    include/icons.hpp
    include/PluginManifest.hpp
    include/Progress.hpp
    include/RLMMInterface.hpp
    include/ToolkitPaths.hpp
    include/UdkBuild.hpp
    include/UdkFolder.hpp
    resources.qrc
    src/ClassRecord.cpp
    src/ClassSets.cpp
    src/ClassTasks.cpp
    src/CoreDecryption.cpp
    src/CorePackages.cpp
    src/DummyClasses.cpp
    src/DummyClassesWidget.cpp
    src/EngineIni.cpp
    src/GeneratedClasses.cpp
    src/icons.cpp
    src/UdkBuild.cpp
    src/UdkFolder.cpp
)
target_include_directories(DummyClasses PRIVATE include)
target_compile_definitions(DummyClasses PRIVATE PLUGIN_VERSION="${PLUGIN_VERSION}")
target_link_libraries(DummyClasses PRIVATE DummyGenCore Qt6::Core Qt6::Gui Qt6::Widgets)

install(TARGETS DummyClasses DESTINATION .)
