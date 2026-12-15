cmake_minimum_required(VERSION 3.24)
project(GTA6DiscordRPC LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "GTA6DiscordRPC is a Windows x64 ViceHook plugin.")
endif()

add_library(GTA6DiscordRPC SHARED
    src/main.cpp
)

target_compile_features(GTA6DiscordRPC PRIVATE cxx_std_20)
target_include_directories(GTA6DiscordRPC PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/vendor/ViceHook"
)
target_link_libraries(GTA6DiscordRPC PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/vendor/ViceHook/ViceHook.lib"
)
target_compile_definitions(GTA6DiscordRPC PRIVATE NOMINMAX)
if(MSVC)
    target_compile_options(GTA6DiscordRPC PRIVATE /W4 /permissive- /EHsc)
    set_property(TARGET GTA6DiscordRPC PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set_target_properties(GTA6DiscordRPC PROPERTIES
    PREFIX ""
    SUFFIX ".asi"
    OUTPUT_NAME "GTA6DiscordRPC"
)

add_custom_command(TARGET GTA6DiscordRPC POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/GTA6DiscordRPC.ini"
        "$<TARGET_FILE_DIR:GTA6DiscordRPC>/GTA6DiscordRPC.ini"
)
