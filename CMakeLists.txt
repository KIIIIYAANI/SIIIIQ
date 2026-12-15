cmake_minimum_required(VERSION 3.22)
project(Meltdeck VERSION 0.2.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# Local fixes to JUCE (a submodule): applied once, skipped when already in
foreach(_patch IN ITEMS juce-coreaudio-buffersize.patch)
    set(_p "${CMAKE_CURRENT_SOURCE_DIR}/patches/${_patch}")
    execute_process(COMMAND git apply --reverse --check "${_p}" WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/JUCE"
                    RESULT_VARIABLE _already OUTPUT_QUIET ERROR_QUIET)
    if(NOT _already EQUAL 0)
        execute_process(COMMAND git apply "${_p}" WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/JUCE" RESULT_VARIABLE _res)
        if(NOT _res EQUAL 0)
            message(FATAL_ERROR "Could not apply patches/${_patch} to JUCE")
        endif()
    endif()
endforeach()

add_subdirectory(JUCE)

juce_add_binary_data(MeltdeckDocs SOURCES Docs/Manual.html)

juce_add_plugin(Meltdeck
    COMPANY_NAME "SIIIIQ"
    PRODUCT_NAME "SIIIIQ"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Docs/icon/siiiiq_icon.svg"
    BUNDLE_ID "com.meltdeck.meltdeck"
    PLUGIN_MANUFACTURER_CODE Mltd
    PLUGIN_CODE Mlt1
    FORMATS Standalone VST3 AU
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SIIIIQ records audio from your microphone or audio interface, only when you press REC or turn on the input monitor."
    PLIST_TO_MERGE "<plist><dict><key>NSAudioCaptureUsageDescription</key><string>SIIIIQ records what your computer plays, only when you pick the Computer Audio source in the sampler.</string></dict></plist>"
    COPY_PLUGIN_AFTER_BUILD TRUE
    VST3_CATEGORIES Instrument Sampler Fx)

target_sources(Meltdeck PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Deck.cpp
    Source/ExternalIO.cpp
    Source/Metadata.mm
    Source/StemSeparator.cpp
    Source/Breakdown.cpp
    Source/StemEngine.mm
    Source/SystemAudio.mm
    Source/Pressure.mm
    Source/RightClick.mm)

target_include_directories(Meltdeck PRIVATE ThirdParty/signalsmith-stretch ThirdParty)

target_compile_definitions(Meltdeck PUBLIC
    SIIIIQ_VERSION="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1
    # macOS: paint only the dirty areas (a Metal layer), not the box around all of them; the UI repaints
    # many small areas (scopes, lamps, meters) that would otherwise merge into one big repaint
    JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)

target_link_libraries(Meltdeck
    PRIVATE MeltdeckDocs
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        "-framework AVFoundation"
        "-framework CoreMedia"
        "-framework CoreML"
        "-framework Accelerate"
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Headless test harness: cmake -DMELTDECK_TESTS=ON
option(MELTDECK_TESTS "Build headless test harness" OFF)
if(MELTDECK_TESTS)
    juce_add_console_app(MeltdeckTest PRODUCT_NAME "MeltdeckTest")
    target_sources(MeltdeckTest PRIVATE
        Tests/TestMain.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Deck.cpp
        Source/ExternalIO.cpp Source/Metadata.mm Source/StemSeparator.cpp Source/Breakdown.cpp Source/StemEngine.mm Source/SystemAudio.mm Source/Pressure.mm Source/RightClick.mm)
    target_include_directories(MeltdeckTest PRIVATE ThirdParty/signalsmith-stretch ThirdParty)
    target_compile_definitions(MeltdeckTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1
        JucePlugin_Name="SIIIIQ" JUCE_MODAL_LOOPS_PERMITTED=1 SIIIIQ_VERSION="${PROJECT_VERSION}")
    target_link_libraries(MeltdeckTest PRIVATE MeltdeckDocs juce::juce_audio_utils juce::juce_dsp "-framework AVFoundation" "-framework CoreMedia"
        "-framework CoreML" "-framework Accelerate" juce::juce_recommended_config_flags)
endif()

# Open source from the app: the app's own source ships inside it (Contents/Resources/Source), so anyone can read
# or change it. MATRIX ADMIN > SOURCE CODE opens it.
if(TARGET Meltdeck_Standalone)
    add_custom_command(TARGET Meltdeck_Standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:Meltdeck_Standalone>/Resources/Source"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Source" "$<TARGET_BUNDLE_CONTENT_DIR:Meltdeck_Standalone>/Resources/Source/Source"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Tests" "$<TARGET_BUNDLE_CONTENT_DIR:Meltdeck_Standalone>/Resources/Source/Tests"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/Docs" "$<TARGET_BUNDLE_CONTENT_DIR:Meltdeck_Standalone>/Resources/Source/Docs"
        COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt" "${CMAKE_CURRENT_SOURCE_DIR}/README.md" "$<TARGET_BUNDLE_CONTENT_DIR:Meltdeck_Standalone>/Resources/Source/"
        COMMAND codesign --force --deep --sign - "$<TARGET_BUNDLE_DIR:Meltdeck_Standalone>"
        VERBATIM)
endif()
