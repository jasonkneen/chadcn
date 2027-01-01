cmake_minimum_required(VERSION 3.25)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" SHADCN_VERSION LIMIT_COUNT 1)
project(shadcn_cpp VERSION ${SHADCN_VERSION} LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(SHADCN_BUILD_WIDGETS "Build native Qt widgets" ON)
option(SHADCN_BUILD_GPU "Build the optional 3cpp UI renderer" OFF)
option(SHADCN_BUILD_MEDIA "Build the optional native video player" OFF)
option(SHADCN_BUILD_TESTS "Build local development tests" OFF)
option(SHADCN_BUILD_EXAMPLES "Build the component gallery" ${PROJECT_IS_TOP_LEVEL})
option(SHADCN_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(SHADCN_WARNINGS_AS_ERRORS "Treat project warnings as errors" OFF)

function(shadcn_target target)
    target_compile_features(${target} PUBLIC cxx_std_23)
    if(NOT DEFINED CMAKE_CXX_STANDARD AND "cxx_std_26" IN_LIST CMAKE_CXX_COMPILE_FEATURES)
        target_compile_features(${target} PRIVATE cxx_std_26)
    endif()
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        if(SHADCN_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        # -Wsuggest-override is not implied by -Wall. Without it a missing override compiles
        # cleanly on GCC and only fails the WebAssembly build under clang, which is how a
        # virtual Dialog::open slipped through a local build once.
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wsuggest-override)
        if(SHADCN_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
        if(SHADCN_SANITIZERS)
            target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
            target_link_options(${target} PUBLIC -fsanitize=address,undefined)
        endif()
    endif()
endfunction()

# The component archives link the Qt installation supplied by the application.
add_library(shadcn_core STATIC src/core.cpp src/ai_core.cpp)
add_library(shadcn::core ALIAS shadcn_core)
set_target_properties(shadcn_core PROPERTIES EXPORT_NAME core)
shadcn_target(shadcn_core)
target_include_directories(shadcn_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)


if(SHADCN_BUILD_WIDGETS)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
    # Compile and moc each family separately. Reuse the same objects in the
    # legacy complete archive so direct libshadcn_widgets.a users keep working.
    set(shadcn_families base canvas ai werk collections)
    set(werk_groups werk_controls werk_layout werk_search werk_files werk_editor
        werk_changes werk_composer werk_conversation werk_tools werk_tasks)
    set(collection_groups studio_blocks business agent_controls knowledge billing workbench effects agent_composer feedback_form)
    foreach(group IN LISTS collection_groups)
        list(APPEND collection_headers include/shadcn/${group}.hpp)
        list(APPEND collection_demos examples/gallery/${group}.cpp)
        list(APPEND collections_sources src/${group}.cpp include/shadcn/${group}.hpp)
    endforeach()
    set(werk_headers include/shadcn/werk.hpp include/shadcn/werk_icons.hpp)
    foreach(group IN LISTS werk_groups)
        list(APPEND werk_headers include/shadcn/${group}.hpp)
        list(APPEND werk_demos examples/gallery/${group}.cpp)
        # File previews and diffs are also used by feedback and inline artifacts.
        if(group MATCHES "^werk_(files|changes)$")
            list(APPEND ai_sources src/${group}.cpp include/shadcn/${group}.hpp)
        else()
            list(APPEND werk_sources src/${group}.cpp include/shadcn/${group}.hpp)
        endif()
    endforeach()
    set(base_sources src/widgets.cpp src/overlays.cpp src/controls.cpp src/data.cpp
        src/navigation.cpp src/rows.cpp src/accessibility.cpp src/werk_icons.cpp src/werk_bot_icons.cpp
        include/shadcn/widgets.hpp include/shadcn/overlays.hpp include/shadcn/controls.hpp
        include/shadcn/data.hpp include/shadcn/navigation.hpp include/shadcn/rows.hpp assets/fonts/fonts.qrc)
    if(EMSCRIPTEN)
        list(APPEND base_sources src/accessibility_web.cpp)
    endif()
    set(canvas_sources src/canvas.cpp src/canvas_graph.cpp src/canvas_nodes.cpp src/canvas_edges.cpp
        include/shadcn/canvas.hpp include/shadcn/sketch_canvas.hpp src/sketch_canvas.cpp)
    list(APPEND ai_sources src/ai_primitives.cpp src/ai_elements.cpp src/ai_elements_ext.cpp
        src/microphones.cpp src/feedback.cpp include/shadcn/feedback.hpp
        include/shadcn/ai.hpp include/shadcn/ai_elements_ext.hpp
        include/shadcn/inline_artifact.hpp src/inline_artifact.cpp include/shadcn/artifact_plugin.hpp
        src/jsx.cpp src/jsx_style.cpp src/jsx_view.cpp)
    list(APPEND collections_sources assets/agent-composer/composer.qrc)
    set(base_dependencies shadcn::core Qt6::Widgets)
    set(canvas_dependencies shadcn::base)
    set(ai_dependencies shadcn::canvas)
    set(werk_dependencies shadcn::ai)
    set(collections_dependencies shadcn::werk)
    foreach(family IN LISTS shadcn_families)
        set(target shadcn_${family})
        add_library(${target}_objects OBJECT ${${family}_sources})
        set_target_properties(${target}_objects PROPERTIES AUTOMOC ON AUTORCC ON)
        shadcn_target(${target}_objects)
        target_link_libraries(${target}_objects PRIVATE shadcn::core Qt6::Widgets)
        add_library(${target} STATIC $<TARGET_OBJECTS:${target}_objects>)
        add_library(shadcn::${family} ALIAS ${target})
        set_target_properties(${target} PROPERTIES EXPORT_NAME ${family})
        shadcn_target(${target})
        target_link_libraries(${target} PUBLIC ${${family}_dependencies})
        list(APPEND family_targets ${target})
        list(APPEND widget_objects $<TARGET_OBJECTS:${target}_objects>)
    endforeach()
    add_library(shadcn_widgets STATIC ${widget_objects})
    add_library(shadcn::widgets ALIAS shadcn_widgets)
    set_target_properties(shadcn_widgets PROPERTIES EXPORT_NAME widgets)
    shadcn_target(shadcn_widgets)
    target_link_libraries(shadcn_widgets PUBLIC shadcn::core Qt6::Widgets)
    if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        foreach(target shadcn_ai shadcn_widgets)
            target_link_libraries(${target} PRIVATE "-framework CoreAudio" "-framework CoreFoundation")
        endforeach()
    endif()

    if(SHADCN_BUILD_EXAMPLES)
        # Build exactly the same pages on desktop and in Qt WebAssembly. Only
        # browser services (ACP, compiler workers, isolated output) cross into JS.
        set(gallery_pages examples/gallery/agent_page.cpp examples/gallery/studio_page.cpp
            examples/gallery/elements_page.cpp examples/gallery/themes_page.cpp examples/gallery/workflow.cpp
            examples/gallery/transcript_page.cpp examples/gallery/werk_page.cpp examples/gallery/blocks_page.cpp
            examples/gallery/collections.cpp ${collection_demos})
        qt_add_executable(shadcn_gallery examples/gallery/main.cpp examples/gallery/demos.cpp
            examples/gallery/host.cpp examples/gallery/services.cpp examples/gallery/blocks.cpp
            ${gallery_pages} ${werk_demos})
        qt_add_resources(shadcn_gallery gallery_sources PREFIX "/examples"
            BASE "${CMAKE_CURRENT_SOURCE_DIR}/examples/gallery"
            FILES examples/gallery/blocks.cpp examples/gallery/demos.cpp ${gallery_pages} ${werk_demos})
        qt_add_resources(shadcn_gallery studio_examples PREFIX "/programs"
            BASE "${CMAKE_CURRENT_SOURCE_DIR}/examples/wasm/programs"
            FILES examples/wasm/programs/cpp23.cpp examples/wasm/programs/easing.cpp
                examples/wasm/programs/music.cpp examples/wasm/programs/palette.cpp
                examples/wasm/programs/terminal.cpp examples/wasm/programs/transcript.cpp)
        shadcn_target(shadcn_gallery)
        # The Agent Composer client talks directly to the supplied project’s local API.
        find_package(Qt6 6.8 REQUIRED COMPONENTS Network)
        target_link_libraries(shadcn_gallery PRIVATE shadcn::widgets Qt6::Network)
        if(EMSCRIPTEN)
            target_link_options(shadcn_gallery PRIVATE --bind)
        else()
            target_compile_definitions(shadcn_gallery PRIVATE
                SHADCN_DESKTOP_SERVICES="${CMAKE_CURRENT_SOURCE_DIR}/tools/acp-bridge/server.mjs")
            # Starts the agents as child processes, which a browser cannot do.
            qt_add_executable(shadcn_agent_chat examples/agent-chat/main.cpp)
            shadcn_target(shadcn_agent_chat)
            target_link_libraries(shadcn_agent_chat PRIVATE shadcn::widgets)
            target_compile_definitions(shadcn_agent_chat PRIVATE
                SHADCN_ACP_ADAPTERS="${CMAKE_CURRENT_SOURCE_DIR}/tools/acp-bridge/node_modules/@agentclientprotocol")
        endif()
        if(SHADCN_BUILD_MEDIA)
            # The media block is defined later, so link it here and let the demos decide
            # at configure time whether the video player is part of the gallery.
            target_link_libraries(shadcn_gallery PRIVATE shadcn::media)
            target_compile_definitions(shadcn_gallery PRIVATE SHADCN_GALLERY_MEDIA=1
                SHADCN_GALLERY_MEDIA_ASSET="${CMAKE_CURRENT_SOURCE_DIR}/assets/media/shadow-sample.mp4")
        endif()
    endif()
endif()

if(SHADCN_BUILD_GPU)
    include(cmake/gpu.cmake)
endif()

if(SHADCN_BUILD_MEDIA)
    if(NOT SHADCN_BUILD_WIDGETS)
        message(FATAL_ERROR "SHADCN_BUILD_MEDIA requires SHADCN_BUILD_WIDGETS")
    endif()
    # aqtinstall publishes no Qt Multimedia module for wasm_singlethread, so the browser
    # build decodes through emscripten instead. Everything else in the component is
    # unchanged, so both platforms share one widget and one transport.
    if(EMSCRIPTEN)
        set(SHADCN_MEDIA_NATIVE OFF)
    else()
        set(SHADCN_MEDIA_NATIVE ON)
    endif()
    if(SHADCN_MEDIA_NATIVE)
        find_package(Qt6 6.8.2 REQUIRED COMPONENTS Multimedia)
        foreach(module Gui Multimedia)
            if(NOT TARGET Qt6::${module}Private)
                find_package(Qt6 6.8.2 REQUIRED COMPONENTS ${module}Private)
            endif()
        endforeach()
    endif()
    if(SHADCN_MEDIA_NATIVE)
        add_library(shadcn_media STATIC src/media.cpp include/shadcn/media.hpp)
    else()
        # The headers carry the Q_OBJECT classes, so AUTOMOC must see them directly rather
        # than through the .cpp that includes them.
        add_library(shadcn_media STATIC src/media.cpp src/web_playback.cpp
            include/shadcn/media.hpp src/web_playback.hpp)
    endif()
    add_library(shadcn::media ALIAS shadcn_media)
    set_target_properties(shadcn_media PROPERTIES AUTOMOC ON EXPORT_NAME media)
    shadcn_target(shadcn_media)
    if(SHADCN_MEDIA_NATIVE)
        target_link_libraries(shadcn_media PUBLIC shadcn::widgets Qt6::Multimedia
            PRIVATE $<BUILD_INTERFACE:Qt6::GuiPrivate> $<BUILD_INTERFACE:Qt6::MultimediaPrivate>)
    else()
        target_link_libraries(shadcn_media PUBLIC shadcn::widgets)
    endif()
    if(SHADCN_BUILD_EXAMPLES AND SHADCN_MEDIA_NATIVE)
        qt_add_executable(shadcn_video_player examples/video-player/main.cpp)
        shadcn_target(shadcn_video_player)
        target_link_libraries(shadcn_video_player PRIVATE shadcn::media)
    endif()
    install(TARGETS shadcn_media EXPORT shadcnMediaTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(EXPORT shadcnMediaTargets NAMESPACE shadcn:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shadcn)
    install(FILES include/shadcn/media.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/shadcn)
endif()

if(SHADCN_BUILD_TESTS)
    enable_testing()
    add_executable(shadcn_core_test tests/core_ftlc_test.cpp)
    shadcn_target(shadcn_core_test)
    target_link_libraries(shadcn_core_test PRIVATE shadcn::core)
    add_test(NAME core COMMAND shadcn_core_test)
    if(SHADCN_BUILD_WIDGETS)
        find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
        foreach(group IN ITEMS accessibility widgets overlays controls data navigation feedback rows sidebar rail_item tabs_list ai ai_elements_ext inline_artifact canvas canvas_graph ${werk_groups} ${collection_groups})
            add_executable(shadcn_${group}_test tests/${group}_test.cpp)
            set_target_properties(shadcn_${group}_test PROPERTIES AUTOMOC ON)
            shadcn_target(shadcn_${group}_test)
            add_test(NAME ${group} COMMAND shadcn_${group}_test)
            target_link_libraries(shadcn_${group}_test PRIVATE shadcn::widgets Qt6::Test)
            set_tests_properties(${group} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endforeach()
        if(TARGET shadcn_gallery)
            add_executable(shadcn_gallery_accessibility_test tests/gallery_accessibility_test.cpp
                $<FILTER:$<TARGET_OBJECTS:shadcn_gallery>,EXCLUDE,/main\\.cpp>)
            set_target_properties(shadcn_gallery_accessibility_test PROPERTIES AUTOMOC ON)
            shadcn_target(shadcn_gallery_accessibility_test)
            target_link_libraries(shadcn_gallery_accessibility_test PRIVATE
                shadcn::widgets Qt6::Network Qt6::Test $<$<BOOL:${SHADCN_BUILD_MEDIA}>:shadcn::media>
                $<$<BOOL:${SHADCN_BUILD_GPU}>:shadcn::gpu>)
            add_test(NAME gallery_accessibility COMMAND shadcn_gallery_accessibility_test)
            set_tests_properties(gallery_accessibility PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endif()
        if(SHADCN_BUILD_MEDIA)
            # The media cases decode real frames, so they need a fixture. Generate it once at
            # configure time when ffmpeg is present; otherwise the suite reports the gap
            # instead of silently passing.
            set(shadcn_media_fixture "${CMAKE_CURRENT_BINARY_DIR}/media/fixture.mkv")
            find_program(SHADCN_FFMPEG ffmpeg)
            if(SHADCN_FFMPEG)
                file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/media")
                file(GLOB shadcn_media_subtitles "${CMAKE_CURRENT_SOURCE_DIR}/tests/media/captions.srt")
                if(shadcn_media_subtitles)
                    execute_process(
                        COMMAND "${SHADCN_FFMPEG}" -y -loglevel error
                            -f lavfi -i testsrc2=size=320x180:rate=24:duration=6
                            -f lavfi -i sine=frequency=440:duration=6
                            -i "${shadcn_media_subtitles}"
                            -c:v libvpx-vp9 -b:v 300k -c:a libopus -b:a 64k -c:s srt
                            -metadata:s:s:0 language=eng
                            "${shadcn_media_fixture}"
                        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
                        RESULT_VARIABLE shadcn_media_result
                        OUTPUT_QUIET ERROR_QUIET)
                    if(NOT shadcn_media_result EQUAL 0)
                        file(REMOVE "${shadcn_media_fixture}")
                    endif()
                endif()
            endif()
            add_executable(shadcn_media_test tests/media_test.cpp)
            set_target_properties(shadcn_media_test PROPERTIES AUTOMOC ON)
            shadcn_target(shadcn_media_test)
            target_link_libraries(shadcn_media_test PRIVATE shadcn::media Qt6::Test)
            if(SHADCN_BUILD_GPU)
                target_compile_definitions(shadcn_media_test PRIVATE SHADCN_TEST_MEDIA_METAL)
                target_link_libraries(shadcn_media_test PRIVATE shadcn::gpu)
            endif()
            add_test(NAME media COMMAND shadcn_media_test)
            # The offscreen plugin decodes media but cannot present frames, so the cases that
            # need a real renderer report a skip. Point this at a virtual display such as
            # Xvfb to run the whole suite: cmake -DSHADCN_MEDIA_PLATFORM=xcb.
            set(SHADCN_MEDIA_PLATFORM "offscreen" CACHE STRING
                "Qt platform plugin for the media suite")
            set_tests_properties(media PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=${SHADCN_MEDIA_PLATFORM};SHADCN_TEST_VIDEO=${shadcn_media_fixture};SHADCN_TEST_CAPTIONS=${shadcn_media_fixture};SHADCN_TEST_CAPTURE=${CMAKE_CURRENT_BINARY_DIR}/media/capture.png"
                TIMEOUT 900)
        endif()
    endif()
endif()

install(TARGETS shadcn_core EXPORT shadcnCoreTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(EXPORT shadcnCoreTargets NAMESPACE shadcn:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shadcn)
install(FILES include/shadcn/core.hpp include/shadcn/ai_core.hpp include/shadcn/artifact.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/shadcn)
if(SHADCN_BUILD_WIDGETS)
    install(TARGETS shadcn_widgets ${family_targets} EXPORT shadcnTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(EXPORT shadcnTargets NAMESPACE shadcn:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shadcn)
    install(FILES ${werk_headers} ${collection_headers} include/shadcn/canvas.hpp include/shadcn/shadcn.hpp include/shadcn/widgets.hpp include/shadcn/overlays.hpp include/shadcn/controls.hpp include/shadcn/data.hpp include/shadcn/navigation.hpp include/shadcn/feedback.hpp include/shadcn/rows.hpp include/shadcn/ai.hpp include/shadcn/ai_elements_ext.hpp
        include/shadcn/inline_artifact.hpp include/shadcn/artifact_plugin.hpp include/shadcn/sketch_canvas.hpp
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/shadcn)
endif()
configure_package_config_file(cmake/shadcnConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/shadcnConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shadcn)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/shadcnConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY ExactVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/shadcnConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/shadcnConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/shadcn)
install(FILES LICENSE LICENSES/shadcn-MIT.txt LICENSES/Geist-OFL.txt LICENSES/ui-components-MIT.txt
    LICENSES/tailwindcss-MIT.txt LICENSES/werk-Apache-2.0.txt LICENSES/werk-notice.txt LICENSES/lucide-ISC.txt
    LICENSES/chadcn-MIT.txt
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/shadcn-cpp)
