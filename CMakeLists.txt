cmake_minimum_required(VERSION 3.22)

# Statische MSVC-Runtime: das Plugin braucht kein extra VC++-Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Versionsnummer kommt aus der Datei VERSION (wird beim Release hochgezählt)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" APP_VERSION LIMIT_COUNT 1)
string(STRIP "${APP_VERSION}" APP_VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(PbOscilloscope VERSION ${APP_VERSION})

add_subdirectory(libs/JUCE)
include(design/DesignSystem.cmake)
include(kit/PbKit.cmake)

# Teile ohne Editor (auch im Messprogramm): Strahl, Formen, Generator, Phosphor (Software-Renderer)
set(SCOPE_CORE Source/Beam.cpp Source/Shapes.cpp Source/Generator.cpp Source/OscilloscopeDsp.cpp Source/Phosphor.cpp)
# Gerät: Gehäuse, Bedienelemente, Bildröhre (OpenGL)
set(SCOPE_UI Source/Controls.cpp Source/ScopeGl.cpp Source/ScopeEditor.cpp)

pb_add_plugin(PbOscilloscope
    NAME        "FH Oscilloscope"
    CODE        Oscp
    CATEGORIES  Fx Analyzer
    SOURCES     ${SCOPE_CORE} ${SCOPE_UI} Source/Plugin.cpp
    DSP_SOURCES ${SCOPE_CORE}
    TEST        Tests/OscilloscopeTest.cpp
    STRINGS     Source/Strings.cpp)

target_link_libraries(PbOscilloscope PRIVATE juce::juce_opengl)
target_link_libraries(PbOscilloscopeTest PRIVATE juce::juce_gui_basics)

# Prüfung am ganzen Plugin (gegen den Plugin-Code gelinkt): Durchlauf bitgenau, Latenz 0, Zustand, Link
add_executable(PbOscilloscopePluginTest Tests/PluginTest.cpp)
target_link_libraries(PbOscilloscopePluginTest PRIVATE PbOscilloscope)
target_compile_definitions(PbOscilloscopePluginTest PRIVATE $<TARGET_PROPERTY:PbOscilloscope,COMPILE_DEFINITIONS>)
target_include_directories(PbOscilloscopePluginTest PRIVATE $<TARGET_PROPERTY:PbOscilloscope,INCLUDE_DIRECTORIES>)
target_compile_features(PbOscilloscopePluginTest PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(PbOscilloscopePluginTest PRIVATE /utf-8)
endif()
add_test(NAME PbOscilloscopePluginTest COMMAND PbOscilloscopePluginTest)

# Live-Prüfung der Bildröhre auf der GPU (braucht einen Bildschirm, nicht im CI): GlCheck.exe [xy|yt|gen] [sekunden]
add_executable(PbOscilloscopeGlCheck WIN32 Tests/GlCheck.cpp)
target_link_libraries(PbOscilloscopeGlCheck PRIVATE PbOscilloscope)
target_compile_definitions(PbOscilloscopeGlCheck PRIVATE $<TARGET_PROPERTY:PbOscilloscope,COMPILE_DEFINITIONS>)
target_include_directories(PbOscilloscopeGlCheck PRIVATE $<TARGET_PROPERTY:PbOscilloscope,INCLUDE_DIRECTORIES>)
target_compile_features(PbOscilloscopeGlCheck PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(PbOscilloscopeGlCheck PRIVATE /utf-8)
    target_link_options(PbOscilloscopeGlCheck PRIVATE /SUBSYSTEM:CONSOLE)
endif()

# Demo-Video (nur lokal, wenn FH Viewer daneben liegt - dessen MP4-Schreiber): DemoVideo.exe <datei.mp4>
set(FH_VIEWER_MP4 "${CMAKE_CURRENT_SOURCE_DIR}/../PB Viewer/Source/Mp4Writer.cpp")
if(EXISTS "${FH_VIEWER_MP4}")
    add_executable(PbOscilloscopeDemoVideo Tests/DemoVideo.cpp "${FH_VIEWER_MP4}")
    target_link_libraries(PbOscilloscopeDemoVideo PRIVATE PbOscilloscope)
    target_compile_definitions(PbOscilloscopeDemoVideo PRIVATE $<TARGET_PROPERTY:PbOscilloscope,COMPILE_DEFINITIONS>)
    target_include_directories(PbOscilloscopeDemoVideo PRIVATE $<TARGET_PROPERTY:PbOscilloscope,INCLUDE_DIRECTORIES>
                               "${CMAKE_CURRENT_SOURCE_DIR}/../PB Viewer/Source")
    target_compile_features(PbOscilloscopeDemoVideo PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(PbOscilloscopeDemoVideo PRIVATE /utf-8)
    endif()
endif()

design_system_add_test()
