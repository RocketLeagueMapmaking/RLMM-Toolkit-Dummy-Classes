cmake_minimum_required(VERSION 3.21)
project(DummyClasses LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# For PluginManifest.hpp. The release workflow sets it to the tag.
set(PLUGIN_VERSION "0.0.0-dev" CACHE STRING "Version of the plugin")

add_subdirectory(core)

set(CMAKE_AUTOMOC ON)

# More modules, such as Network, go here and in target_link_libraries
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_library(DummyClasses MODULE
    include/DummyClasses.hpp
    include/DummyClassesWidget.hpp
    include/PluginManifest.hpp
    include/RLMMInterface.hpp
    src/DummyClasses.cpp
    src/DummyClassesWidget.cpp
)
target_include_directories(DummyClasses PRIVATE include)
target_compile_definitions(DummyClasses PRIVATE PLUGIN_VERSION="${PLUGIN_VERSION}")
target_link_libraries(DummyClasses PRIVATE DummyGenCore Qt6::Core Qt6::Gui Qt6::Widgets)

install(TARGETS DummyClasses DESTINATION .)
