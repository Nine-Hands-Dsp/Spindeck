cmake_minimum_required(VERSION 3.22)

# macOS : binaire universel (Apple Silicon + Intel), macOS 10.13 minimum (avant project())
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "" FORCE)
endif()

project(Spindeck VERSION 1.2.6)

# JUCE 8.0.15 :
#  1) dossier indique avec -DJUCE_DIR=...            (copie locale)
#  2) dossier JUCE/ place a cote de ce fichier       (copie locale)
#  3) sinon telechargement de l'archive zip (Internet, sans git)
if(NOT DEFINED JUCE_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/JUCE")
endif()
if(DEFINED JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    message(STATUS "Spindeck : JUCE local -> ${JUCE_DIR}")
    add_subdirectory("${JUCE_DIR}" JUCE)
else()
    include(FetchContent)
    message(STATUS "Spindeck : telechargement de JUCE 8.0.15 (archive zip)")
    FetchContent_Declare(JUCE
        URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.15.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_binary_data(SpinAssets SOURCES nine_hands_logo_blanc.png nine_hands_logo_noir.png
    assets/arm.png assets/arm_shadow.png assets/arm_base.png assets/lever.png assets/lever_up.png
    assets/fonts/Poppins-Regular.ttf assets/fonts/Poppins-Medium.ttf assets/fonts/Poppins-Bold.ttf)

if(APPLE)
  set(SPIN_FORMATS VST3 AU Standalone)
else()
  set(SPIN_FORMATS VST3 Standalone)
endif()

# instrument : la piste Reaper doit etre armee avec le monitoring, entree MIDI = ION Discover DJ
juce_add_plugin(Spindeck
  COMPANY_NAME "NINE HANDS | DSP"
  PLUGIN_MANUFACTURER_CODE Wiga
  PLUGIN_CODE WgSd
  FORMATS ${SPIN_FORMATS}
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  VST3_CATEGORIES Instrument Sampler
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  PRODUCT_NAME "Spindeck"
  ICON_BIG assets/spindeck_icon_1024.png       # icone de Spindeck.exe / Spindeck.app (tools/make_icon.py)
  ICON_SMALL assets/spindeck_icon_256.png
  BUNDLE_ID com.ninehandsdsp.spindeck
  COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Spindeck PRIVATE
  PluginProcessor.cpp
  PluginEditor.cpp
  NativeWindow.cpp
  StandaloneApp.cpp
  Track.cpp
  Spokes.cpp)


# verrou de taille de la fenetre du DAW (jamais sous 60 %, jamais au-dela de 150 %)
if(APPLE)
  target_sources(Spindeck PRIVATE WindowMinSize.mm)
  target_link_libraries(Spindeck PRIVATE "-framework Cocoa")
else()
  target_sources(Spindeck PRIVATE WindowMinSize.cpp)
endif()
if(WIN32)
  target_link_libraries(Spindeck PRIVATE comctl32 user32)
endif()
target_compile_definitions(Spindeck PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_USE_MP3AUDIOFORMAT=1
  JUCE_USE_FLAC=1
  JUCE_USE_OGGVORBIS=1
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)   # application autonome : StandaloneApp.cpp

target_link_libraries(Spindeck
  PRIVATE
    SpinAssets
    juce::juce_audio_utils
    juce::juce_dsp
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
