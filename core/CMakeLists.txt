cmake_minimum_required(VERSION 3.21)
project(DummyGenCore LANGUAGES CXX)

# Reading packages and writing dummy classes, without Qt, so that other tools can use it as well
add_library(DummyGenCore STATIC
    ClassFilter.cpp
    ClassFilter.hpp
    Generator.cpp
    Generator.hpp
    OrderedMap.hpp
    Package.cpp
    Package.hpp
    PackageCheck.cpp
    PackageCheck.hpp
    Script.cpp
    Script.hpp
    Target.cpp
    Target.hpp
    Text.cpp
    Text.hpp
    Value.cpp
    Value.hpp
    World.cpp
    World.hpp
    Writer.cpp
    Writer.hpp
)
target_include_directories(DummyGenCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(DummyGenCore PUBLIC cxx_std_17)
set_target_properties(DummyGenCore PROPERTIES POSITION_INDEPENDENT_CODE ON)
