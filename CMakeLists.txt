cmake_minimum_required(VERSION 3.22)
project(SampleSynth VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)
if(EXISTS "${CMAKE_SOURCE_DIR}/JUCE/CMakeLists.txt")
  add_subdirectory(JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(juce)
endif()
juce_add_plugin(SampleSynth
  PRODUCT_NAME "Sample Synth"
  COMPANY_NAME "Prisma Audio"
  BUNDLE_ID com.prismaaudio.samplesynth
  PLUGIN_MANUFACTURER_CODE PrsA
  PLUGIN_CODE SmpS
  FORMATS VST3
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  VST3_CATEGORIES Instrument Sampler
  COPY_PLUGIN_AFTER_BUILD FALSE)
juce_add_binary_data(SampleSynthData SOURCES Assets/Carlito-Bold.ttf Assets/Glass.flac Assets/Voices.flac Assets/Kalimba.flac Assets/Rain.flac)
target_sources(SampleSynth PRIVATE Source/Plugin.cpp Source/Editor.cpp)
target_compile_definitions(SampleSynth PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(SampleSynth PRIVATE SampleSynthData juce::juce_audio_utils
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
if(BUILD_TESTS)
  juce_add_console_app(ss_test PRODUCT_NAME ss_test)
  target_sources(ss_test PRIVATE tests/test.cpp Source/Plugin.cpp Source/Editor.cpp)
  target_compile_definitions(ss_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="Sample Synth")
  target_link_libraries(ss_test PRIVATE SampleSynthData juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
