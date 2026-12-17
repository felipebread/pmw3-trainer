cmake_minimum_required(VERSION 4.2)
project(pmw3_trainer LANGUAGES C CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "pmw3-trainer requires MSVC targeting Win32 (x86). Use the win32 preset.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

add_compile_options(/W4 /WX /permissive- /utf-8)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

set(PMW3_TRAINER_DISPLAY_VERSION "1.0" CACHE STRING "Version shown in the trainer UI and launcher")
if(PMW3_TRAINER_DISPLAY_VERSION STREQUAL "" OR PMW3_TRAINER_DISPLAY_VERSION MATCHES "[\r\n]")
    message(FATAL_ERROR "PMW3_TRAINER_DISPLAY_VERSION must be a nonempty single-line label")
endif()
string(REPLACE "\\" "\\\\" PMW3_TRAINER_DISPLAY_VERSION_ESCAPED "${PMW3_TRAINER_DISPLAY_VERSION}")
string(REPLACE "\"" "\\\"" PMW3_TRAINER_DISPLAY_VERSION_ESCAPED "${PMW3_TRAINER_DISPLAY_VERSION_ESCAPED}")
configure_file(include/build/version.hpp.in generated/version.hpp @ONLY)
add_library(trainer_version INTERFACE)
target_include_directories(trainer_version INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# One pinned MinHook instance serves the two persistent entry dispatchers.
# The pinned source and its BSD-2-Clause license are kept in-tree so builds
# never download code or depend on a machine-wide package manager.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static dependencies" FORCE)
add_subdirectory(third_party/minhook EXCLUDE_FROM_ALL)
target_compile_options(minhook PRIVATE /W3 /WX-)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/SHA256SUMS.txt")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/SHA256SUMS.txt" imgui_checksums)
foreach(imgui_record IN LISTS imgui_checksums)
    if(NOT imgui_record MATCHES "^([0-9a-f]+)  (.+)$")
        message(FATAL_ERROR "Invalid Dear ImGui checksum record")
    endif()
    set(imgui_expected "${CMAKE_MATCH_1}")
    set(imgui_source "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/${CMAKE_MATCH_2}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${imgui_source}")
    file(SHA256 "${imgui_source}" imgui_actual)
    if(NOT imgui_actual STREQUAL imgui_expected)
        message(FATAL_ERROR "Pinned Dear ImGui source changed: ${imgui_source}")
    endif()
endforeach()
add_library(imgui STATIC third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_dx9.cpp third_party/imgui/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC third_party/imgui)
target_compile_options(imgui PRIVATE /W3 /WX-)
target_link_libraries(imgui PUBLIC d3d9 dwmapi imm32)
add_library(trainer_renderer STATIC src/ui/renderer.cpp src/ui/render_hooks.cpp src/ui/input.cpp src/ui/input_hooks.cpp src/ui/metro.cpp src/ui/feature_controls.cpp src/ui/render_profile.cpp)
target_include_directories(trainer_renderer PUBLIC src/ui src/hooks include .)
target_link_libraries(trainer_renderer PUBLIC imgui comctl32 trainer_version)

# Logging, build identity, PE parsing and live-byte verification.
add_library(trainer_common STATIC src/common/logging.cpp src/common/identity.cpp src/common/settings.cpp)
target_include_directories(trainer_common PUBLIC src/common include . PRIVATE src/ui third_party/imgui)
target_link_libraries(trainer_common PUBLIC bcrypt trainer_version)

function(add_runtime target)
    add_library(${target} SHARED
        src/runtime/runtime.cpp src/runtime/settings_worker.cpp
        src/runtime/runtime_spine.cpp src/runtime/feature_modules.cpp
        src/runtime/command_queue.cpp
        src/features/player_values.cpp
        src/features/conditional_behaviors.cpp
        src/features/multipliers.cpp
        src/features/abilities.cpp
        src/features/engine_commands.cpp
        src/hooks/multiplier_hooks.cpp
        src/hooks/ability_hooks.cpp
        src/hooks/conditional_hooks.cpp
        src/hooks/hook_registry.cpp
        src/runtime/runtime.def)
    set_target_properties(${target} PROPERTIES OUTPUT_NAME "pmw3-trainer.Runtime")
    target_include_directories(${target} PRIVATE src/runtime src/hooks src/features)
    target_link_libraries(${target} PRIVATE trainer_common minhook trainer_renderer)
endfunction()

add_runtime(trainer_runtime)

# Attachment, bootstrap and endpoint client used by the launcher and tests.
add_library(trainer_attach STATIC src/launcher/attach.cpp)
target_include_directories(trainer_attach PUBLIC src/launcher)
target_link_libraries(trainer_attach PUBLIC trainer_common)

add_library(trainer_diagnostics STATIC src/launcher/diagnostics.cpp src/launcher/status.cpp)
target_link_libraries(trainer_diagnostics PUBLIC trainer_attach)
add_executable(trainer_launcher src/launcher/main.cpp)
set_target_properties(trainer_launcher PROPERTIES OUTPUT_NAME "pmw3-trainer")
target_link_libraries(trainer_launcher PRIVATE trainer_diagnostics shell32)
add_dependencies(trainer_launcher trainer_runtime)

include(CTest)
# Source trees without tests/ build only the launcher and runtime.
if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    # Test-only runtimes. They accept tests/attach_target.exe instead of the
    # game and live in separate directories; the shipping DLL never has them.
    add_runtime(trainer_runtime_testtarget)
    target_compile_definitions(trainer_runtime_testtarget PRIVATE PMW3_TRAINER_TEST_PROFILE)
    set_target_properties(trainer_runtime_testtarget PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/testtarget"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/testtarget")
    add_runtime(trainer_runtime_testskew)
    target_compile_definitions(trainer_runtime_testskew PRIVATE
        PMW3_TRAINER_TEST_PROFILE PMW3_TRAINER_RUNTIME_VERSION=0x000005FFu)
    set_target_properties(trainer_runtime_testskew PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/testskew"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/testskew")

    # Stand-in target process with the required fixed base.
    add_executable(attach_target tests/attach_target.cpp)
    target_include_directories(attach_target PRIVATE .)
    target_link_options(attach_target PRIVATE /FIXED /BASE:0x400000 /DYNAMICBASE:NO /OPT:NOICF /INCREMENTAL:NO
        "/DEF:${CMAKE_CURRENT_SOURCE_DIR}/tests/attach_target.def")
    target_link_libraries(attach_target PRIVATE advapi32)

    # A DLL whose DllMain holds the loader lock, to make LoadLibraryW time out.
    add_library(slow_loader SHARED tests/slow_loader.cpp)

    add_executable(runtime_harness tests/runtime_harness.cpp)
    target_include_directories(runtime_harness PRIVATE include)
    add_dependencies(runtime_harness trainer_runtime)

    add_executable(attach_harness tests/attach_harness.cpp)
    target_link_libraries(attach_harness PRIVATE trainer_diagnostics)
    add_dependencies(attach_harness trainer_runtime_testtarget trainer_runtime_testskew attach_target slow_loader)

    add_executable(settings_tests tests/settings_tests.cpp)
    target_link_libraries(settings_tests PRIVATE trainer_common)
    add_test(NAME persistent_settings COMMAND settings_tests)
    add_executable(diagnostics_tests tests/diagnostics_tests.cpp)
    target_link_libraries(diagnostics_tests PRIVATE trainer_diagnostics)
    add_dependencies(diagnostics_tests trainer_launcher)
    add_test(NAME diagnostic_export COMMAND diagnostics_tests "$<TARGET_FILE:trainer_launcher>")
    add_executable(logging_tests tests/logging_tests.cpp)
    target_link_libraries(logging_tests PRIVATE trainer_common)
    add_test(NAME logging COMMAND logging_tests)
    add_executable(settings_worker_tests tests/settings_worker_tests.cpp src/runtime/settings_worker.cpp)
    target_include_directories(settings_worker_tests PRIVATE src/runtime)
    target_link_libraries(settings_worker_tests PRIVATE trainer_common)
    add_test(NAME settings_worker COMMAND settings_worker_tests)

    add_executable(profile_check tests/profile_check.cpp)
    target_link_libraries(profile_check PRIVATE trainer_common)

    add_executable(runtime_spine_tests
        tests/runtime_spine_tests.cpp
        src/ui/feature_controls.cpp
        src/ui/render_profile.cpp
        src/runtime/runtime_spine.cpp src/runtime/feature_modules.cpp
        src/runtime/command_queue.cpp
        src/features/player_values.cpp
        src/features/conditional_behaviors.cpp
        src/features/multipliers.cpp
        src/features/abilities.cpp
        src/features/engine_commands.cpp
        src/hooks/multiplier_hooks.cpp
        src/hooks/ability_hooks.cpp
        src/hooks/conditional_hooks.cpp
        src/hooks/hook_registry.cpp)
    target_include_directories(runtime_spine_tests PRIVATE src/runtime src/hooks src/features src/common include .)
    target_compile_definitions(runtime_spine_tests PRIVATE PMW3_TRAINER_TEST_SEAMS)
    target_link_libraries(runtime_spine_tests PRIVATE minhook)
    # The synthetic inline-assembly caller saves/restores EBX explicitly; MSVC
    # still emits C4731 in unoptimized Debug builds because EBX is a frame base.
    target_compile_options(runtime_spine_tests PRIVATE /wd4731)
    target_link_options(runtime_spine_tests PRIVATE /INCREMENTAL:NO /OPT:NOICF)

    add_executable(abilities_tests
        tests/abilities_tests.cpp
        src/ui/render_profile.cpp
        src/runtime/runtime_spine.cpp src/runtime/feature_modules.cpp src/runtime/command_queue.cpp
        src/features/player_values.cpp src/features/conditional_behaviors.cpp
        src/features/multipliers.cpp src/features/abilities.cpp src/features/engine_commands.cpp
        src/hooks/multiplier_hooks.cpp src/hooks/ability_hooks.cpp
        src/hooks/conditional_hooks.cpp src/hooks/hook_registry.cpp)
    target_include_directories(abilities_tests PRIVATE src/runtime src/hooks src/features src/common include .)
    target_compile_definitions(abilities_tests PRIVATE PMW3_TRAINER_TEST_SEAMS)
    target_compile_options(abilities_tests PRIVATE /wd4731)
    target_link_options(abilities_tests PRIVATE /INCREMENTAL:NO /OPT:NOICF)
    target_link_libraries(abilities_tests PRIVATE minhook)

    add_executable(engine_commands_tests
        tests/engine_commands_tests.cpp
        src/ui/render_profile.cpp
        src/runtime/runtime_spine.cpp src/runtime/feature_modules.cpp src/runtime/command_queue.cpp
        src/features/player_values.cpp src/features/conditional_behaviors.cpp
        src/features/multipliers.cpp src/features/abilities.cpp src/features/engine_commands.cpp
        src/hooks/multiplier_hooks.cpp src/hooks/ability_hooks.cpp
        src/hooks/conditional_hooks.cpp src/hooks/hook_registry.cpp)
    target_include_directories(engine_commands_tests PRIVATE src/runtime src/hooks src/features src/common include .)
    target_compile_definitions(engine_commands_tests PRIVATE PMW3_TRAINER_TEST_SEAMS)
    target_link_options(engine_commands_tests PRIVATE /INCREMENTAL:NO /OPT:NOICF)
    target_link_libraries(engine_commands_tests PRIVATE minhook)

    add_executable(ownership_span_tests tests/ownership_span_tests.cpp src/hooks/hook_registry.cpp)
    target_include_directories(ownership_span_tests PRIVATE src/hooks)
    target_link_libraries(ownership_span_tests PRIVATE minhook)
    add_library(trainer_renderer_test STATIC src/ui/renderer.cpp src/ui/render_hooks.cpp src/ui/input.cpp src/ui/input_hooks.cpp src/ui/metro.cpp src/ui/feature_controls.cpp src/ui/render_profile.cpp)
    target_include_directories(trainer_renderer_test PUBLIC src/ui src/hooks include .)
    target_compile_definitions(trainer_renderer_test PUBLIC PMW3_RENDERER_TEST_SEAMS)
    target_link_libraries(trainer_renderer_test PUBLIC imgui comctl32 trainer_version)
    add_executable(renderer_benchmark tests/renderer_benchmark.cpp)
    include(cmake/renderer_benchmark_backend.cmake)
    pmw3_add_benchmark_backend(renderer_benchmark)
    target_link_libraries(renderer_benchmark PRIVATE trainer_renderer_test)
    add_executable(render_profile_tests tests/render_profile_tests.cpp src/ui/render_profile.cpp)
    target_include_directories(render_profile_tests PRIVATE src/ui include)
    add_executable(renderer_tests tests/renderer_tests.cpp src/hooks/hook_registry.cpp)
    target_link_libraries(renderer_tests PRIVATE trainer_renderer_test minhook)
    target_link_options(renderer_tests PRIVATE /INCREMENTAL:NO /OPT:NOICF)
    add_executable(input_tests tests/input_tests.cpp src/hooks/hook_registry.cpp)
    target_link_libraries(input_tests PRIVATE trainer_renderer_test minhook)
    target_link_options(input_tests PRIVATE /INCREMENTAL:NO /OPT:NOICF)
    add_executable(metro_tests tests/metro_tests.cpp)
    target_link_libraries(metro_tests PRIVATE trainer_renderer_test)
    add_executable(feature_bindings_tests tests/feature_bindings_tests.cpp src/runtime/command_queue.cpp)
    target_include_directories(feature_bindings_tests PRIVATE src/runtime)
    target_compile_definitions(feature_bindings_tests PRIVATE PMW3_TRAINER_TEST_SEAMS)
    target_link_libraries(feature_bindings_tests PRIVATE trainer_renderer_test)
    add_executable(feature_catalog_tests tests/feature_catalog_tests.cpp)
    target_include_directories(feature_catalog_tests PRIVATE include)
    add_dependencies(feature_catalog_tests trainer_launcher)

    add_test(NAME runtime_bootstrap COMMAND runtime_harness "$<TARGET_FILE:trainer_runtime>")
    add_test(NAME launcher_local_check COMMAND trainer_launcher --local-check)
    add_test(NAME attach_offline COMMAND attach_harness
        "$<TARGET_FILE:attach_target>" "$<TARGET_FILE:trainer_runtime_testtarget>"
        "$<TARGET_FILE:trainer_runtime_testskew>" "$<TARGET_FILE:slow_loader>")
    set(PMW3_GAME_EXECUTABLE "" CACHE FILEPATH
        "Supported game executable used by the offline profile check")
    if(PMW3_GAME_EXECUTABLE)
        add_test(NAME profile_matches_game COMMAND profile_check "${PMW3_GAME_EXECUTABLE}")
        set_tests_properties(profile_matches_game PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
    endif()
    add_test(NAME runtime_spine COMMAND runtime_spine_tests)
    add_test(NAME stateful_abilities COMMAND abilities_tests)
    add_test(NAME ownership_spans COMMAND ownership_span_tests)
    add_test(NAME engine_commands COMMAND engine_commands_tests)
    add_test(NAME dx9_renderer COMMAND renderer_tests)
    set_tests_properties(dx9_renderer PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE)
    add_test(NAME render_profile COMMAND render_profile_tests)
    set_tests_properties(render_profile PROPERTIES TIMEOUT 15)
    add_test(NAME overlay_input COMMAND input_tests)
    set_tests_properties(overlay_input PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
    add_test(NAME overlay_input_background COMMAND input_tests --background-only)
    set_tests_properties(overlay_input_background PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
    add_test(NAME metro_ui COMMAND metro_tests)
    add_test(NAME feature_bindings COMMAND feature_bindings_tests)
    add_test(NAME feature_catalog_cli COMMAND feature_catalog_tests "$<TARGET_FILE:trainer_launcher>")
    set_tests_properties(feature_catalog_cli PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
    set_tests_properties(feature_bindings PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
    set_tests_properties(metro_ui PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE)
    set_tests_properties(runtime_bootstrap PROPERTIES
        TIMEOUT 15
        ENVIRONMENT "LOCALAPPDATA=${CMAKE_BINARY_DIR}/test-data/$<CONFIG>/harness")
    set_tests_properties(launcher_local_check PROPERTIES
        TIMEOUT 15
        ENVIRONMENT "LOCALAPPDATA=${CMAKE_BINARY_DIR}/test-data/$<CONFIG>/launcher")
    set_tests_properties(attach_offline PROPERTIES
        TIMEOUT 180
        ENVIRONMENT "LOCALAPPDATA=${CMAKE_BINARY_DIR}/test-data/$<CONFIG>/attach")
    set_tests_properties(runtime_spine PROPERTIES TIMEOUT 30)
    set_tests_properties(stateful_abilities ownership_spans engine_commands PROPERTIES TIMEOUT 30)
endif()
