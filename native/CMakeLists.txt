cmake_minimum_required(VERSION 3.20)
project(FenderScaleAssistant LANGUAGES CXX)

add_library(FenderScaleAssistant SHARED
    src/dllmain.cpp
    src/inline_hook.cpp
    src/scale_hooks.cpp
    src/state_sync.cpp
)

target_compile_features(FenderScaleAssistant PRIVATE cxx_std_20)
target_compile_definitions(FenderScaleAssistant PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(FenderScaleAssistant PRIVATE user32 shell32 ole32 version)

if(MSVC)
    target_compile_options(FenderScaleAssistant PRIVATE /utf-8 /W4 /EHsc /O2)
endif()
