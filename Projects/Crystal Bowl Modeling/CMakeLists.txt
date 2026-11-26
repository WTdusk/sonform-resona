cmake_minimum_required(VERSION 3.22)
project(CrystalBowl VERSION 0.1.0 LANGUAGES C CXX)

add_library(CrystalBowlDSP STATIC src/BowlEngine.cpp)
target_compile_features(CrystalBowlDSP PUBLIC cxx_std_17)
target_include_directories(CrystalBowlDSP PUBLIC src)
enable_testing()
add_executable(CrystalBowlChecks tests/BowlChecks.cpp)
target_link_libraries(CrystalBowlChecks PRIVATE CrystalBowlDSP)
add_test(NAME crystal_bowl_dsp COMMAND CrystalBowlChecks)

option(CRYSTAL_BOWL_PLUGIN "Build the JUCE instrument" ON)
if(CRYSTAL_BOWL_PLUGIN)
    set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../JUCE-9.0.2" CACHE PATH "JUCE source tree")
    add_subdirectory("${JUCE_DIR}" juce EXCLUDE_FROM_ALL)
    add_subdirectory("../../shared" sonform_shared EXCLUDE_FROM_ALL)
    juce_add_plugin(CrystalBowl
        COMPANY_NAME "SONFORM"
        BUNDLE_ID "com.sonform.crystalbowl"
        PLUGIN_MANUFACTURER_CODE Hpmd
        PLUGIN_CODE Crbw
        PRODUCT_NAME "SONFORM Resona"
        FORMATS VST3 Standalone
        IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(CrystalBowl PRIVATE src/Plugin.cpp src/ResonaEditor.h)
    target_sources(CrystalBowl_Standalone PRIVATE src/StandaloneApp.cpp)
    target_compile_definitions(CrystalBowl_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    target_compile_definitions(CrystalBowl PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(CrystalBowl PRIVATE CrystalBowlDSP sonform::dsp sonform::look juce::juce_audio_utils juce::juce_recommended_config_flags)

    juce_add_console_app(ResonaPluginChecks PRODUCT_NAME "Resona Plugin Checks")
    target_sources(ResonaPluginChecks PRIVATE tests/PluginChecks.cpp)
    target_link_libraries(ResonaPluginChecks PRIVATE CrystalBowl juce::juce_audio_utils)
    add_test(NAME resona_plugin COMMAND ResonaPluginChecks)
endif()
