cmake_minimum_required(VERSION 3.22)
include(cmake/Version.cmake)
project(MpOsc VERSION ${MPOSC_VERSION_NUMERIC} LANGUAGES CXX)
configure_file(cmake/Version.h.in generated/MpOscVersion.h @ONLY)
file(WRITE "${CMAKE_BINARY_DIR}/application.json"
     "{\"name\":\"${MPOSC_APP_NAME}\",\"version\":\"${MPOSC_VERSION}\"}\n")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Qt's executable finalizer also needs to see pxs::oscclient's optional WebSockets target here.
find_package(Qt6 REQUIRED COMPONENTS Widgets Network Multimedia OPTIONAL_COMPONENTS WebSockets)
# Shared Pixel Stereo code (the OSC codec), pinned as a submodule
set(PXS_BUILD_TESTS OFF)
option(PXS_CORE_BUILD_RTMIDI "Build the bundled native MIDI backend" ON)
add_subdirectory(third_party/pxs-qt EXCLUDE_FROM_ALL)
# Before pxs-av: its Syphon sources need these languages enabled from the top directory.
if(APPLE)
    enable_language(C OBJC OBJCXX)
endif()
# NDI, Syphon and Spout are pxs-av's; MpOsc keeps its own OMT backend.
set(PXS_AV_NDI ON)
set(PXS_AV_OMT OFF)
set(PXS_AV_AUDIO OFF)
set(PXS_AV_SYPHON ON) # macOS only
set(PXS_AV_SPOUT ON)  # Windows only
add_subdirectory(third_party/pxs-av EXCLUDE_FROM_ALL)
qt_add_executable(MpOsc WIN32 MACOSX_BUNDLE
    src/app/main.cpp src/app/Configuration.cpp src/app/SelfTest.cpp src/app/SelfTest.h
    src/engine/OmtVideo.cpp src/engine/NdiVideo.cpp src/engine/Destinations.cpp src/engine/MediaPipeClient.cpp src/engine/MediaPipeClient.h
    src/engine/MediaPipeRuntime.cpp src/engine/SignalFilters.cpp src/engine/SignalFilters.h src/engine/Signals.cpp src/engine/VideoInput.cpp src/engine/VideoInput.h
    src/ui/About.cpp src/ui/About.h src/ui/HoverHints.cpp src/ui/HoverHints.h src/ui/SignalMeter.h src/ui/SignalPanel.cpp src/ui/SignalPanel.h src/ui/SignalWidgets.h
    src/ui/Theme.cpp src/ui/TrackingOverlay.cpp
    src/ui/VideoPreview.h)
# Sources include each other by file name: engine (no widgets), ui (widgets), app (entry point and self-test)
target_include_directories(MpOsc PRIVATE src/app src/engine src/ui)
qt_add_resources(MpOsc "branding" PREFIX "/" FILES assets/MpOsc.png)
if(APPLE)
    target_sources(MpOsc PRIVATE assets/MpOsc.icns)
    set_source_files_properties(assets/MpOsc.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
elseif(WIN32)
    target_sources(MpOsc PRIVATE assets/windows.rc)
    set_property(SOURCE assets/windows.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/MpOsc.ico")
    target_include_directories(MpOsc PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets")
endif()
set_target_properties(MpOsc PROPERTIES AUTOMOC ON)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS scripts/mediapipe_worker.py)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/scripts/mediapipe_worker.py" WORKER)
configure_file(src/engine/Worker.h.in generated/Worker.h @ONLY)
target_include_directories(MpOsc PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(MpOsc PRIVATE Qt6::Widgets Qt6::Network Qt6::Multimedia pxs::osc pxs::theme pxs::widgets pxs::tree pxs::bind pxs::oscquery pxs::interaction pxs::filterview pxs::devicesview pxs::devicemanager pxs-av::ndi)
set_target_properties(MpOsc PROPERTIES OUTPUT_NAME "${MPOSC_APP_NAME}"
    MACOSX_BUNDLE_GUI_IDENTIFIER com.pixelstereo.mp-osc
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/Info.plist.in")

if(APPLE)
    set_target_properties(MpOsc PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED ON)
    target_sources(MpOsc PRIVATE src/engine/SyphonInput.mm src/engine/SyphonOutput.mm)
    set_source_files_properties(src/engine/SyphonInput.mm src/engine/SyphonOutput.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(MpOsc PRIVATE pxs-av::syphon "-framework Foundation" "-framework Metal")
elseif(WIN32)
    target_compile_definitions(MpOsc PRIVATE NOMINMAX)
    target_sources(MpOsc PRIVATE src/engine/SpoutInput.cpp src/engine/SpoutOutput.cpp src/engine/SpoutDevice.h)
    target_link_libraries(MpOsc PRIVATE pxs-av::spout d3d11)
endif()

# The signal panel and its filters, in a window of their own (no camera, no MediaPipe)
option(MPOSC_TESTS "Build the interface tests" ON)
if(MPOSC_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(mposc_ui_test tests/ui_test.cpp src/app/Configuration.cpp
        src/engine/Destinations.cpp src/engine/SignalFilters.cpp src/engine/Signals.cpp
        src/ui/HoverHints.cpp src/ui/SignalPanel.cpp src/ui/Theme.cpp src/ui/TrackingOverlay.cpp)
    set_target_properties(mposc_ui_test PROPERTIES AUTOMOC ON)
    target_include_directories(mposc_ui_test PRIVATE src/app src/engine src/ui)
    target_link_libraries(mposc_ui_test PRIVATE Qt6::Widgets Qt6::Network Qt6::Test pxs::osc pxs::tree pxs::theme pxs::widgets pxs::interaction pxs::filterview pxs::devicesview pxs::devicemanager)
    add_test(NAME ui COMMAND mposc_ui_test)
    set_tests_properties(ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1")
endif()
