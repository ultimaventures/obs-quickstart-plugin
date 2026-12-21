# Unit tests for the plugin's pure-logic modules.
#
# The test binary compiles the real module TU and links the real Qt, libobs
# and obs-frontend-api, but there is no OBS runtime in the build step, so
# the OBS C functions touched by the tested paths are stubbed in the test TU
# (see profile_tests.cpp). No source refactor of the module is needed.

include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
    URL_HASH
        SHA256=f179ec217f9b3b3f3c6e8b02d3e7eda997b49e4ce26d6b235c9053bec9c0bf9f
)
# For Windows: prevent gtest from overriding the parent project's CRT choice.
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
# Don't install googletest: CI builds only the plugin target on macOS, so the
# gtest libs are never built there and `cmake --install` would fail looking
# for them. Tests still build and run via ctest on every platform.
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(INSTALL_GMOCK OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(
    profile_tests
    ${CMAKE_CURRENT_LIST_DIR}/profile_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/profile/profile-module.cpp
)
target_include_directories(
    profile_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/src/profile
)
target_link_libraries(
    profile_tests
    PRIVATE
        OBS::libobs
        OBS::obs-frontend-api
        Qt6::Core
        Qt6::Widgets
        GTest::gtest_main
)

add_executable(
    settings_tests
    ${CMAKE_CURRENT_LIST_DIR}/settings_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/settings/settings-module.cpp
    # stepRecordingQualityDown calls monitoring's pure ladder table;
    # that TU makes no OBS/Qt calls, so it links into this binary
    # without stubs.
    ${PROJECT_SOURCE_DIR}/src/monitoring/monitoring-module.cpp
)
target_include_directories(
    settings_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/src/settings
)
target_link_libraries(
    settings_tests
    PRIVATE
        OBS::libobs
        OBS::obs-frontend-api
        Qt6::Core
        Qt6::Widgets
        GTest::gtest_main
)

# The monitoring module's pure logic (monitoring-module.cpp) makes no
# OBS or Qt calls, so its test binary needs neither — it links gtest
# only and runs anywhere.
add_executable(
    monitoring_tests
    ${CMAKE_CURRENT_LIST_DIR}/monitoring_tests.cpp
    ${PROJECT_SOURCE_DIR}/src/monitoring/monitoring-module.cpp
)
target_include_directories(
    monitoring_tests
    PRIVATE ${PROJECT_SOURCE_DIR}/src/monitoring
)
target_link_libraries(monitoring_tests PRIVATE GTest::gtest_main)

include(GoogleTest)

if(WIN32)
    # Windows: the test executables are run by ctest, but dependency DLLs
    # are not on the loader PATH in CI, so the executable dies at startup
    # with 0xc0000135 (STATUS_DLL_NOT_FOUND). $<TARGET_RUNTIME_DLLS>
    # covers the direct deps (Qt, libobs, obs-frontend-api); the remaining
    # DLLs (libcurl, w32-pthreads, ...) ship in the prebuilt windows-deps
    # package and the obs-studio Development install. No CMake target models
    # those DLLs, so glob their directories; the set stays correct across
    # dependency version bumps.
    #
    # Staging happens exactly once in a dedicated target that both test
    # targets depend on: two parallel POST_BUILD copies racing on the same
    # destination directory intermittently left a truncated DLL behind,
    # which the loader reported as 0xc0000135 for the second test binary.
    file(
        GLOB _obs_test_dll_dirs
        "${PROJECT_SOURCE_DIR}/.deps/bin/64bit"
        "${PROJECT_SOURCE_DIR}/.deps/obs-deps-*/bin"
        "${PROJECT_SOURCE_DIR}/.deps/obs-deps-*/bin/64bit"
    )
    set(_obs_test_dlls "")
    foreach(_obs_test_dll_dir IN LISTS _obs_test_dll_dirs)
        file(GLOB _obs_test_dir_dlls "${_obs_test_dll_dir}/*.dll")
        list(APPEND _obs_test_dlls ${_obs_test_dir_dlls})
    endforeach()
    list(REMOVE_DUPLICATES _obs_test_dlls)
    add_custom_target(
        stage_test_runtime_dlls
        ALL
        COMMAND
            ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:profile_tests>"
        COMMAND
            ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:profile_tests>
            $<TARGET_RUNTIME_DLLS:settings_tests>
            $<TARGET_RUNTIME_DLLS:stability_dialog_qtest> ${_obs_test_dlls}
            "$<TARGET_FILE_DIR:profile_tests>"
        COMMAND_EXPAND_LISTS
        COMMENT "Staging runtime DLLs for unit tests"
        VERBATIM
    )
    add_dependencies(profile_tests stage_test_runtime_dlls)
    add_dependencies(settings_tests stage_test_runtime_dlls)
endif()

# Discover tests at ctest time, not at build time: running the test
# executables during the build races with parallel build activity
# (DLL staging, antivirus scans), which produced sporadic loader failures.
# By ctest time the build -- and the staging above -- is fully complete.
gtest_discover_tests(profile_tests DISCOVERY_MODE PRE_TEST)
gtest_discover_tests(settings_tests DISCOVERY_MODE PRE_TEST)
gtest_discover_tests(monitoring_tests DISCOVERY_MODE PRE_TEST)

if(APPLE)
    # macOS: the test executables link the real libobs and Qt frameworks,
    # which live in .deps and are not on the loader path when the test
    # binaries run (dyld: Library not loaded: @rpath/libavcodec.dylib --
    # libobs itself links the FFmpeg dylibs shipped in the prebuilt
    # macos-deps package under .deps/obs-deps-*/lib, which the earlier
    # rpath list missed).
    # cmake/macos/xcode.cmake sets CMAKE_SKIP_RPATH for the Xcode generator,
    # so the BUILD_RPATH property is a no-op on CI; pass -rpath straight to
    # the linker instead, which bypasses CMake's rpath machinery entirely.
    file(
        GLOB _obs_test_qt_lib_dirs
        "${PROJECT_SOURCE_DIR}/.deps/obs-deps-qt6-*/lib"
    )
    file(
        GLOB _obs_test_prebuilt_lib_dirs
        "${PROJECT_SOURCE_DIR}/.deps/obs-deps-*/lib"
    )
    set(_obs_test_rpaths
        "${PROJECT_SOURCE_DIR}/.deps/Frameworks"
        "${PROJECT_SOURCE_DIR}/.deps/lib"
        ${_obs_test_qt_lib_dirs}
        ${_obs_test_prebuilt_lib_dirs}
    )
    list(REMOVE_DUPLICATES _obs_test_rpaths)
    set(_obs_test_rpath_link_options "")
    foreach(_obs_test_rpath IN LISTS _obs_test_rpaths)
        list(
            APPEND
            _obs_test_rpath_link_options
            "LINKER:-rpath,${_obs_test_rpath}"
        )
    endforeach()
    target_link_options(profile_tests PRIVATE ${_obs_test_rpath_link_options})
    target_link_options(settings_tests PRIVATE ${_obs_test_rpath_link_options})
endif()

# QTest harness for the stability dialog: real dialog TU, injected
# frontend seam, stubbed collaborators (see the test TU). Runs
# headless via QT_QPA_PLATFORM=offscreen (set as a test property so
# every CI runner exercises the same path).
# The obs-deps prebuilt Qt (Windows/macOS) ships without the Test
# module; CI installs matching Qt 6.8.3 qtbase via aqt and points
# QT_TEST_CMAKE_DIR at its lib/cmake. Ubuntu's system Qt has Test.
if(DEFINED ENV{QT_TEST_CMAKE_DIR})
    find_package(
        Qt6Test
        REQUIRED
        HINTS "$ENV{QT_TEST_CMAKE_DIR}"
        NO_DEFAULT_PATH
    )
else()
    find_package(Qt6 COMPONENTS Test REQUIRED)
endif()
add_executable(
    stability_dialog_qtest
    ${CMAKE_CURRENT_LIST_DIR}/stability_dialog_qtest.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/stability-dialog.cpp
    ${PROJECT_SOURCE_DIR}/src/monitoring/monitoring-module.cpp
    ${PROJECT_SOURCE_DIR}/src/ui/stability-dialog.hpp
    ${PROJECT_SOURCE_DIR}/src/monitoring/monitoring-monitor.hpp
)
set_target_properties(stability_dialog_qtest PROPERTIES AUTOMOC ON)
target_include_directories(
    stability_dialog_qtest
    PRIVATE ${PROJECT_SOURCE_DIR}/src
)
target_link_libraries(
    stability_dialog_qtest
    PRIVATE OBS::libobs OBS::obs-frontend-api Qt6::Core Qt6::Widgets Qt6::Test
)
add_test(NAME stability_dialog_qtest COMMAND stability_dialog_qtest -v2)
set(_qtest_environment "QT_QPA_PLATFORM=offscreen")
if(DEFINED ENV{QT_TEST_CMAKE_DIR})
    # QT_TEST_CMAKE_DIR is <qt-root>/lib/cmake; platform plugins live
    # in <qt-root>/plugins. Point Qt at them explicitly: the staged
    # Qt6Core.dll copy next to the test exe makes Qt compute its
    # plugin prefix relative to the build tree, where no platforms/
    # directory exists.
    set(_qt_test_cmake_dir "$ENV{QT_TEST_CMAKE_DIR}")
    cmake_path(GET _qt_test_cmake_dir PARENT_PATH _qt_test_lib_parent)
    cmake_path(GET _qt_test_lib_parent PARENT_PATH _qt_test_root)
    set(_qtest_plugin_path "${_qt_test_root}/plugins")
    if(WIN32)
        # Windows: the test exe runs against the obs-deps Qt DLLs
        # staged next to it, and platform plugins use Qt private
        # APIs gated by a build key, so the aqt qoffscreen.dll can
        # be rejected as incompatible with the obs-deps Qt build
        # (same 6.8.3, different configure flags) -- QApplication
        # then blocks on Qt's platform-error dialog and ctest
        # times out with no output. Prefer the obs-deps Qt's own
        # plugins, which match the DLLs actually loaded; aqt is
        # only needed for Qt6Test.dll, a plain library.
        file(
            GLOB _obs_qt_plugin_dirs
            "${PROJECT_SOURCE_DIR}/.deps/obs-deps-qt6-*/plugins"
        )
        if(_obs_qt_plugin_dirs)
            list(GET _obs_qt_plugin_dirs 0 _qtest_plugin_path)
        endif()
        # Make any remaining plugin-load failure diagnosable from
        # the CI log instead of a silent timeout.
        list(APPEND _qtest_environment "QT_DEBUG_PLUGINS=1")
    endif()
    message(STATUS "QTest QT_PLUGIN_PATH=${_qtest_plugin_path}")
    list(APPEND _qtest_environment "QT_PLUGIN_PATH=${_qtest_plugin_path}")
endif()
set_tests_properties(
    stability_dialog_qtest
    PROPERTIES ENVIRONMENT "${_qtest_environment}" TIMEOUT 120
)
if(WIN32)
    add_dependencies(stability_dialog_qtest stage_test_runtime_dlls)
    # Stage the offscreen platform plugin next to the test exe.
    # TARGET_RUNTIME_DLLS copies flat DLLs only; without
    # platforms/qoffscreen.dll, QApplication creation fails platform
    # initialization and Qt blocks on its error dialog -- the CI
    # Windows job hung at this test instead of failing. Prefer the
    # obs-deps Qt's own qoffscreen (build-key match with the staged
    # Qt DLLs; see QT_PLUGIN_PATH above); fall back to the aqt copy.
    set(_qoffscreen_dll "")
    file(
        GLOB _qoffscreen_candidates
        "${PROJECT_SOURCE_DIR}/.deps/obs-deps-qt6-*/plugins/platforms/qoffscreen.dll"
        "${PROJECT_SOURCE_DIR}/.deps/*/plugins/platforms/qoffscreen.dll"
    )
    if(_qoffscreen_candidates)
        list(GET _qoffscreen_candidates 0 _qoffscreen_dll)
    elseif(DEFINED _qt_test_root)
        set(_qoffscreen_candidate
            "${_qt_test_root}/plugins/platforms/qoffscreen.dll"
        )
        if(EXISTS "${_qoffscreen_candidate}")
            set(_qoffscreen_dll "${_qoffscreen_candidate}")
        endif()
    endif()
    message(STATUS "QTest qoffscreen staging source: ${_qoffscreen_dll}")
    if(_qoffscreen_dll)
        add_custom_command(
            TARGET stability_dialog_qtest
            POST_BUILD
            COMMAND
                ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_FILE_DIR:stability_dialog_qtest>/platforms"
            COMMAND
                ${CMAKE_COMMAND} -E copy_if_different "${_qoffscreen_dll}"
                "$<TARGET_FILE_DIR:stability_dialog_qtest>/platforms/"
            COMMENT "Staging qoffscreen platform plugin for QTest"
            VERBATIM
        )
    else()
        message(
            WARNING
            "qoffscreen.dll not found; stability_dialog_qtest may "
            "hang or fail platform initialization on Windows"
        )
    endif()
endif()
if(APPLE)
    target_link_options(
        stability_dialog_qtest
        PRIVATE ${_obs_test_rpath_link_options}
    )
    if(DEFINED ENV{QT_TEST_CMAKE_DIR})
        # QtTest.framework/dylib lives in the aqt install, not .deps.
        cmake_path(GET Qt6Test_DIR PARENT_PATH _qt_test_cmake_parent)
        cmake_path(GET _qt_test_cmake_parent PARENT_PATH _qt_test_lib_dir)
        target_link_options(
            stability_dialog_qtest
            PRIVATE "LINKER:-rpath,${_qt_test_lib_dir}"
        )
    endif()
endif()
