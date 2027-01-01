# MIT License - Copyright (c) fintonlabs.com
cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "")
endif()
project(AudioByFintonlabs VERSION 1.8.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # no separate runtime to install

set(FL_JUCE_PATH "" CACHE PATH "Path to a JUCE checkout (optional)")
if(FL_JUCE_PATH)
    add_subdirectory("${FL_JUCE_PATH}" juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 2c30378c68f3a28774cb91b27bd2321992767d96)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_gui_app(Installer PRODUCT_NAME "Audio by Fintonlabs" COMPANY_NAME "Fintonlabs" BUNDLE_ID com.fintonlabs.audio ICON_BIG assets/icon.png)
juce_generate_juce_header(Installer)
juce_add_binary_data(InstallerAssets SOURCES assets/Archivo-Text.ttf assets/Archivo-Strong.ttf assets/thumb-tenet.jpg assets/thumb-sawhenge.jpg assets/thumb-struay.jpg assets/thumb-dark-creatures.jpg assets/thumb-lothlorien.jpg assets/thumb-amen.jpg assets/thumb-headcase.jpg assets/thumb-windscale.jpg assets/thumb-minim.jpg assets/thumb-kickass.jpg assets/thumb-clinkey.jpg)
target_sources(Installer PRIVATE src/Main.cpp third_party/monocypher/monocypher.c)
target_compile_definitions(Installer PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_REPORT_APP_USAGE=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Installer PRIVATE InstallerAssets juce::juce_core juce::juce_cryptography juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags)
if(WIN32) # plug-in folders on Windows belong to all users
    target_link_options(Installer PRIVATE "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
endif()

add_executable(sign tools/sign.cpp third_party/monocypher/monocypher.c)
