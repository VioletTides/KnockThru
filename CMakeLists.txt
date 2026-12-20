cmake_minimum_required(VERSION 3.16)
project(KnockThru VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Build on 64-bit Linux. The Steam Frame build uses scripts/build-arm64.sh.")
endif()

include(cmake/OpenVRLoader.cmake)
find_package(Threads REQUIRED)

add_library(knockthru_core STATIC src/knock_detector.cpp src/knock_actions.cpp src/config.cpp src/calibrator.cpp src/update.cpp src/report.cpp src/http.cpp src/report_server.cpp src/room_view.cpp src/debug_model.cpp src/usage.cpp)
target_include_directories(knockthru_core PUBLIC src third_party/json)
target_compile_options(knockthru_core PRIVATE -Wall -Wextra -Wpedantic)

add_library(knockthru_ui STATIC src/canvas.cpp src/draw_list.cpp src/debug_view.cpp src/panel.cpp src/panel_main.cpp src/panel_calibration.cpp src/panel_cards.cpp src/panel_debug.cpp src/panel_tour.cpp third_party/qrcodegen/qrcodegen.cpp)
target_include_directories(knockthru_ui PUBLIC src)
target_include_directories(knockthru_ui SYSTEM PRIVATE third_party/stb third_party/qrcodegen)
target_link_libraries(knockthru_ui PUBLIC knockthru_core)
target_compile_options(knockthru_ui PRIVATE -Wall -Wextra -Wpedantic)

add_executable(knockthru src/main.cpp src/app.cpp src/dashboard_panel.cpp src/steamvr.cpp src/poses.cpp src/diagnostics.cpp src/install.cpp src/perf_overlay.cpp src/style.cpp src/sound.cpp src/overlay_texture.cpp)
target_include_directories(knockthru SYSTEM PRIVATE third_party/vulkan/include)
target_link_libraries(knockthru PRIVATE knockthru_core knockthru_ui openvr_loader Threads::Threads ${CMAKE_DL_LIBS})
target_compile_definitions(knockthru PRIVATE KNOCKTHRU_VERSION="${PROJECT_VERSION}")
# The host build is never shipped, so it always compiles the test hook and CI catches breaks in it.
# Releases come from scripts/build-arm64.sh, which leaves the hook out unless KNOCKTHRU_TEST_HOOK=1.
target_compile_definitions(knockthru PRIVATE KNOCKTHRU_TEST_HOOK)
target_compile_options(knockthru PRIVATE -Wall -Wextra -Wpedantic)
add_custom_command(TARGET knockthru POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:knockthru>"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:knockthru>" "$<TARGET_FILE_DIR:knockthru>/knockthru-ctl"
    COMMENT "Copying config, SteamVR action files, and the knockthru-ctl copy")

enable_testing()
add_executable(detector_test tests/detector_test.cpp)
target_link_libraries(detector_test PRIVATE knockthru_core)
target_compile_definitions(detector_test PRIVATE KNOCKTHRU_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
target_compile_options(detector_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME detector COMMAND detector_test)

add_executable(config_test tests/config_test.cpp)
target_link_libraries(config_test PRIVATE knockthru_core)
target_compile_options(config_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME config COMMAND config_test)

add_executable(debug_model_test tests/debug_model_test.cpp)
target_link_libraries(debug_model_test PRIVATE knockthru_core)
target_compile_options(debug_model_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME debug_model COMMAND debug_model_test)

add_executable(update_test tests/update_test.cpp)
target_link_libraries(update_test PRIVATE knockthru_core)
target_compile_options(update_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME update COMMAND update_test)

add_executable(room_view_test tests/room_view_test.cpp)
target_link_libraries(room_view_test PRIVATE knockthru_core Threads::Threads)
target_compile_options(room_view_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME room_view COMMAND room_view_test)
set_tests_properties(room_view PROPERTIES SKIP_RETURN_CODE 77)

add_executable(debug_render_test tests/debug_render_test.cpp)
target_link_libraries(debug_render_test PRIVATE knockthru_ui)
target_compile_options(debug_render_test PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(debug_render_test PRIVATE KNOCKTHRU_FONTS="${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts")
add_test(NAME debug_render COMMAND debug_render_test)

# Renders the dashboard panel in sample states to PNG files, for review.
add_executable(panel_preview tests/panel_preview.cpp)
target_link_libraries(panel_preview PRIVATE knockthru_ui)
target_compile_options(panel_preview PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(panel_preview PRIVATE KNOCKTHRU_FONTS="${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts")

add_executable(icon_test tests/icon_test.cpp)
target_link_libraries(icon_test PRIVATE knockthru_ui)
target_compile_options(icon_test PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME icon COMMAND icon_test)

add_executable(whats_new_test tests/whats_new_test.cpp)
target_link_libraries(whats_new_test PRIVATE knockthru_ui)
target_compile_options(whats_new_test PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(whats_new_test PRIVATE KNOCKTHRU_FONTS="${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts"
    KNOCKTHRU_WHATS_NEW="${CMAKE_CURRENT_SOURCE_DIR}/assets/whats-new.md" KNOCKTHRU_VERSION="${PROJECT_VERSION}")
add_test(NAME whats_new COMMAND whats_new_test)
