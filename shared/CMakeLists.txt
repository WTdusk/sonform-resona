cmake_minimum_required(VERSION 3.22)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(SonformShared LANGUAGES CXX)
    enable_testing()
endif()

add_library(sonform_shared_dsp INTERFACE)
add_library(sonform::dsp ALIAS sonform_shared_dsp)
target_compile_features(sonform_shared_dsp INTERFACE cxx_std_17)
target_include_directories(sonform_shared_dsp INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/dsp")

if(TARGET juce::juce_audio_utils)
    add_library(sonform_shared_look INTERFACE)
    add_library(sonform::look ALIAS sonform_shared_look)
    target_include_directories(sonform_shared_look INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/frontend/juce")
    # The consuming target supplies JUCE and its own module configuration.
endif()

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    add_executable(sonform_dsp_smoke tests/DspSmoke.cpp)
    target_link_libraries(sonform_dsp_smoke PRIVATE sonform::dsp)
    add_test(NAME sonform_dsp_smoke COMMAND sonform_dsp_smoke)
endif()
