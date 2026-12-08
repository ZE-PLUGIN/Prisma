cmake_minimum_required(VERSION 3.22)
project(Prisma VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    add_compile_options(/utf-8)   # os fontes têm acentos
endif()

option(PRISMA_BUILD_PLUGIN "Compilar o plugin (baixa o JUCE)" ON)
option(PRISMA_BUILD_TESTS  "Compilar os testes do motor DSP" ON)

# Motor DSP: C++ puro
add_library(prisma_dsp STATIC Source/dsp/DispersionEngine.cpp)
target_include_directories(prisma_dsp PUBLIC Source)

if(PRISMA_BUILD_TESTS)
    enable_testing()
    add_executable(prisma_tests Tests/EngineTests.cpp)
    target_link_libraries(prisma_tests PRIVATE prisma_dsp)
    add_test(NAME engine COMMAND prisma_tests)
endif()

if(PRISMA_BUILD_PLUGIN)
    include(FetchContent)

    # Mesmas versões que já compilaram no Repique
    set(PRISMA_JUCE_TAG "8.0.17-security" CACHE STRING "Tag do JUCE")
    set(PRISMA_CLAP_TAG "3837f4a6ed2ab0ba46aba69ae5b7041c7c64ce74" CACHE STRING "Commit do clap-juce-extensions")

    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${PRISMA_JUCE_TAG}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)

    # Os submódulos (clap e clap-helpers) são baixados junto
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG ${PRISMA_CLAP_TAG})
    FetchContent_MakeAvailable(clap_juce_extensions)

    # Sem Standalone: não serve para um efeito que depende de MIDI e gera um .exe
    set(PRISMA_FORMATS VST3)
    if(APPLE)
        list(APPEND PRISMA_FORMATS AU)
    endif()

    juce_add_plugin(Prisma
        PRODUCT_NAME "Prisma"
        COMPANY_NAME "ZE Plugin"
        BUNDLE_ID "com.zeplugin.prisma"
        PLUGIN_MANUFACTURER_CODE Zepl
        PLUGIN_CODE Prs1
        FORMATS ${PRISMA_FORMATS}
        VST3_CATEGORIES Fx Filter
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE)

    clap_juce_extensions_plugin(TARGET Prisma
        CLAP_ID "com.zeplugin.prisma"
        CLAP_FEATURES audio-effect filter stereo mono)

    target_sources(Prisma PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)

    target_compile_definitions(Prisma PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(Prisma
        PRIVATE
            prisma_dsp
            juce::juce_audio_utils
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()
