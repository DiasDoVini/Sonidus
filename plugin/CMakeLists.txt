cmake_minimum_required(VERSION 3.22)

project(Sonidus VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Use a local checkout in external/JUCE when present (faster configures), otherwise fetch it.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/external/JUCE/CMakeLists.txt")
    add_subdirectory(external/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# The plugin finds the Python engine through %APPDATA%/Sonidus/settings.json ("engineDir"), then in the per-user
# install folder (%LOCALAPPDATA%/Sonidus/engine, scripts/install-engine.ps1). Development builds also fall back to
# this source tree's engine/ folder; builds for distribution turn that off (-DSONIDUS_DEV_ENGINE=OFF), so the
# binary carries no path of the build machine.
option(SONIDUS_DEV_ENGINE "Fall back to the source tree's engine/ folder" ON)
set(SONIDUS_ENGINE_DEFINE "")
if(SONIDUS_DEV_ENGINE)
    get_filename_component(SONIDUS_ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../engine" ABSOLUTE)
    set(SONIDUS_ENGINE_DEFINE "SONIDUS_ENGINE_DIR=\"${SONIDUS_ENGINE_DIR}\"")
endif()

# VST3 goes to the per-user VST3 folder unless an install location is given (the system folder
# under Program Files needs admin rights).
set(SONIDUS_VST3_DIR "$ENV{LOCALAPPDATA}/Programs/Common/VST3" CACHE PATH "Where the built VST3 is copied")

juce_add_plugin(Sonidus
    COMPANY_NAME "Sonidus"
    COMPANY_WEBSITE "https://sonidus.local"
    BUNDLE_ID "com.sonidus.sonidus"
    PLUGIN_MANUFACTURER_CODE Sndu
    PLUGIN_CODE Snd1
    FORMATS VST3 Standalone
    PRODUCT_NAME "Sonidus"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Tools
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_COPY_DIR "${SONIDUS_VST3_DIR}")

target_sources(Sonidus PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/I18n.cpp
    Source/EngineClient.cpp
    Source/EngineProcess.cpp
    Source/StandaloneAudio.cpp
    Source/Session.cpp
    Source/Batch.cpp
    Source/History.cpp
    Source/StemPlayer.cpp
    Source/LaneFx.cpp
    Source/MidiInstruments.cpp
    Source/LiveBridge.cpp
    Source/ui/SonidusLookAndFeel.cpp
    Source/ui/HistoryPicker.cpp
    Source/ui/LibraryPanel.cpp
    Source/ui/StudioView.cpp
    Source/ui/DropZone.cpp
    Source/ui/JobList.cpp
    Source/ui/SeparatePanel.cpp
    Source/ui/DrumsPanel.cpp
    Source/ui/NotesPanel.cpp
    Source/ui/LaneFxEditor.cpp
    Source/ui/EnhancePanel.cpp
    Source/ui/TransposePanel.cpp
    Source/ui/AudioFxActions.cpp
    Source/ui/Icons.cpp
    Source/ui/Widgets.cpp
    Source/ui/Actions.cpp
    Source/ui/MidiLaneActions.cpp
    Source/ui/ActionsPanel.cpp
    Source/ui/CommandPalette.cpp
    Source/ui/HomeView.cpp
    Source/ui/NavRail.cpp
    Source/ui/QueueDock.cpp
    Source/ui/ToolsView.cpp
    Source/ui/SheetPanel.cpp
    Source/ui/SheetActions.cpp
    Source/SongAnalysis.cpp
    Source/ui/ChordLane.cpp
    Source/ui/AnalysisPanel.cpp
    Source/ui/AnalysisAction.cpp
    Source/ui/SectionLane.cpp
    Source/ui/ClickPanel.cpp
    Source/ui/ExportPanel.cpp
    Source/ui/QueuePanel.cpp)

target_include_directories(Sonidus PRIVATE Source)

if(MSVC)
    target_compile_options(Sonidus PRIVATE /utf-8)
endif()

target_compile_definitions(Sonidus PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    ${SONIDUS_ENGINE_DEFINE})

option(SONIDUS_BUILD_TOOLS "Build dev tools (UI snapshot renderer)" OFF)
if(SONIDUS_BUILD_TOOLS)
    juce_add_gui_app(SonidusSnapshot PRODUCT_NAME "SonidusSnapshot")
    get_target_property(_sonidus_sources Sonidus SOURCES)
    list(FILTER _sonidus_sources INCLUDE REGEX "^Source/.*\\.cpp$")
    target_sources(SonidusSnapshot PRIVATE tools/Snapshot.cpp ${_sonidus_sources})
    target_include_directories(SonidusSnapshot PRIVATE Source)
    if(MSVC)
        target_compile_options(SonidusSnapshot PRIVATE /utf-8)
    endif()
    target_compile_definitions(SonidusSnapshot PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JucePlugin_Name="Sonidus"
        ${SONIDUS_ENGINE_DEFINE})
    target_link_libraries(SonidusSnapshot PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

    # Renders a file through a lane FX preset, like "Apply" in the Studio (to check presets numerically).
    juce_add_console_app(SonidusFxRender PRODUCT_NAME "SonidusFxRender")
    target_sources(SonidusFxRender PRIVATE tools/FxRender.cpp Source/LaneFx.cpp Source/StemPlayer.cpp Source/MidiInstruments.cpp
        Source/EngineClient.cpp Source/EngineProcess.cpp Source/I18n.cpp) # the MIDI synth finds its sound bank via EngineManager
    target_include_directories(SonidusFxRender PRIVATE Source)
    if(MSVC)
        target_compile_options(SonidusFxRender PRIVATE /utf-8)
    endif()
    target_compile_definitions(SonidusFxRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ${SONIDUS_ENGINE_DEFINE})
    target_link_libraries(SonidusFxRender PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)
endif()

target_link_libraries(Sonidus
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Feature .cpp files register their actions with a static ActionRegistry::Registration and are
# referenced by nothing else; without this the linker drops them from Sonidus_SharedCode.lib.
if(MSVC)
    foreach(_fmt Sonidus_VST3 Sonidus_Standalone)
        target_link_options(${_fmt} PRIVATE "/WHOLEARCHIVE:$<TARGET_FILE:Sonidus>")
    endforeach()
endif()
