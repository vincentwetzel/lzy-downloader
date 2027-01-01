cmake_minimum_required(VERSION 3.16)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" LZY_VERSION_BASE LIMIT_COUNT 1)
if(NOT LZY_VERSION_BASE MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must contain a single MAJOR.MINOR.PATCH value")
endif()
if(NOT DEFINED LZY_BUILD_NUMBER OR LZY_BUILD_NUMBER STREQUAL "")
    if(DEFINED ENV{LZY_BUILD_NUMBER} AND NOT "$ENV{LZY_BUILD_NUMBER}" STREQUAL "")
        set(LZY_BUILD_NUMBER "$ENV{LZY_BUILD_NUMBER}")
    else()
        set(LZY_BUILD_NUMBER "0")
    endif()
endif()
if(NOT LZY_BUILD_NUMBER MATCHES "^[0-9]+$" OR LZY_BUILD_NUMBER GREATER 65535)
    message(FATAL_ERROR "LZY_BUILD_NUMBER must be an integer from 0 to 65535")
endif()
# Keep public and package versions three-part; the build number is for Windows metadata.
set(LZY_APP_VERSION "${LZY_VERSION_BASE}")
project(LzyDownloader
    VERSION ${LZY_VERSION_BASE}
    DESCRIPTION "Qt desktop video, audio, playlist, and gallery downloader powered by yt-dlp and gallery-dl"
    HOMEPAGE_URL "https://github.com/vincentwetzel/lzy-downloader"
    LANGUAGES CXX
)

set(LZY_BROWSER_EXTENSION_ID "" CACHE STRING "Published Chrome extension ID for native-host registration")
if(LZY_BROWSER_EXTENSION_ID AND NOT LZY_BROWSER_EXTENSION_ID MATCHES "^[a-p]{32}$")
    message(FATAL_ERROR "LZY_BROWSER_EXTENSION_ID must be a 32-character Chrome extension ID using letters a-p")
endif()
enable_testing()

set(_qt_search_prefixes "")
set(_lzydownloader_using_vcpkg_toolchain OFF)

if(DEFINED CMAKE_TOOLCHAIN_FILE AND CMAKE_TOOLCHAIN_FILE MATCHES "vcpkg[\\/]+scripts[\\/]+buildsystems[\\/]+vcpkg\\.cmake$")
    set(_lzydownloader_using_vcpkg_toolchain ON)
endif()

if(NOT _lzydownloader_using_vcpkg_toolchain)
    foreach(_qt_env_var Qt6_DIR QT_DIR QTDIR)
        if(DEFINED ENV{${_qt_env_var}} AND NOT "$ENV{${_qt_env_var}}" STREQUAL "")
            if(EXISTS "$ENV{${_qt_env_var}}/Qt6Config.cmake")
                get_filename_component(_qt_prefix "$ENV{${_qt_env_var}}/../../.." ABSOLUTE)
                list(APPEND _qt_search_prefixes "${_qt_prefix}")
            elseif(EXISTS "$ENV{${_qt_env_var}}/lib/cmake/Qt6/Qt6Config.cmake")
                list(APPEND _qt_search_prefixes "$ENV{${_qt_env_var}}")
            endif()
        endif()
    endforeach()

    if(WIN32)
        string(SUBSTRING "${CMAKE_SOURCE_DIR}" 0 3 _project_drive)
        file(GLOB _qt_version_dirs LIST_DIRECTORIES true
            "C:/Qt/6.*"
            "D:/Qt/6.*"
            "${_project_drive}Qt/6.*"
        )
        # Qt's MSVC and MinGW packages are not link-compatible. Restrict the
        # automatic search to the kit matching the compiler selected by CMake;
        # otherwise a MinGW configure can accidentally pick msvc2022_64 first
        # and fail at link time with hundreds of unresolved Qt symbols.
        if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            set(_qt_arch_dirs mingw_64)
        elseif(MSVC)
            set(_qt_arch_dirs msvc2022_64 msvc2019_64)
        else()
            set(_qt_arch_dirs mingw_64 msvc2022_64 msvc2019_64)
        endif()
        foreach(_qt_version_dir IN LISTS _qt_version_dirs)
            foreach(_qt_arch_dir IN LISTS _qt_arch_dirs)
                if(EXISTS "${_qt_version_dir}/${_qt_arch_dir}/lib/cmake/Qt6/Qt6Config.cmake")
                    list(APPEND _qt_search_prefixes "${_qt_version_dir}/${_qt_arch_dir}")
                endif()
            endforeach()
        endforeach()
    endif()
endif()

if(_qt_search_prefixes)
    list(REMOVE_DUPLICATES _qt_search_prefixes)
    list(APPEND CMAKE_PREFIX_PATH ${_qt_search_prefixes})
    message(STATUS "Additional Qt search prefixes: ${_qt_search_prefixes}")
endif()

find_package(Qt6 COMPONENTS Core Gui Widgets Network Sql Test Concurrent REQUIRED)

if(UNIX AND NOT APPLE)
    find_package(Qt6 COMPONENTS DBus REQUIRED)
endif()

# A MinGW driver launched by an absolute path still needs its sibling bin
# directory on PATH when it starts cc1plus. This is common for Qt's bundled
# MinGW toolchain, whose runtime DLLs are not in the system PATH by default.
if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    get_filename_component(_lzy_mingw_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(CMAKE_CXX_COMPILER_LAUNCHER
        "${CMAKE_COMMAND};-E;env;PATH=${_lzy_mingw_bin_dir}")
endif()

option(LZY_SKIP_QT_DEPLOY "Skip Qt runtime deployment post-build steps for local developer builds." OFF)

if(WIN32 AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    function(lzy_add_mingw_runtime_deploy target_name)
        get_filename_component(_mingw_runtime_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        foreach(_mingw_runtime_dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
            if(EXISTS "${_mingw_runtime_dir}/${_mingw_runtime_dll}")
                add_custom_command(TARGET ${target_name} POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${_mingw_runtime_dir}/${_mingw_runtime_dll}"
                        "$<TARGET_FILE_DIR:${target_name}>"
                    VERBATIM
                )
            else()
                message(WARNING "MinGW runtime DLL not found: ${_mingw_runtime_dir}/${_mingw_runtime_dll}")
            endif()
        endforeach()
    endfunction()
else()
    function(lzy_add_mingw_runtime_deploy target_name)
    endfunction()
endif()

if(WIN32)
    function(lzy_add_qt_windows_deploy target_name)
        lzy_add_mingw_runtime_deploy(${target_name})
        if(LZY_SKIP_QT_DEPLOY)
            if(DEFINED Qt6_DIR)
                get_filename_component(_qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
                set(_qt_bin_dir "${_qt_prefix}/bin")
                set(_qt_plugins_dir "${_qt_prefix}/plugins")
                foreach(_runtime_dll
                    Qt6Core.dll
                    Qt6Gui.dll
                    Qt6Widgets.dll
                    Qt6Network.dll
                    Qt6Sql.dll
                    Qt6Concurrent.dll
                    Qt6Test.dll
                )
                    if(EXISTS "${_qt_bin_dir}/${_runtime_dll}")
                        add_custom_command(TARGET ${target_name} POST_BUILD
                            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                                "${_qt_bin_dir}/${_runtime_dll}"
                                "$<TARGET_FILE_DIR:${target_name}>"
                            VERBATIM
                        )
                    endif()
                endforeach()

                foreach(_plugin_dir platforms sqldrivers tls imageformats iconengines networkinformation styles)
                    if(EXISTS "${_qt_plugins_dir}/${_plugin_dir}")
                        add_custom_command(TARGET ${target_name} POST_BUILD
                            COMMAND "${CMAKE_COMMAND}" -E copy_directory
                                "${_qt_plugins_dir}/${_plugin_dir}"
                                "$<TARGET_FILE_DIR:${target_name}>/${_plugin_dir}"
                            VERBATIM
                        )
                    endif()
                endforeach()

                set(_qt_minimal_plugin "${_qt_prefix}/plugins/platforms/qminimal.dll")
                if(EXISTS "${_qt_minimal_plugin}")
                    add_custom_command(TARGET ${target_name} POST_BUILD
                        COMMAND "${CMAKE_COMMAND}" -E make_directory
                            "$<TARGET_FILE_DIR:${target_name}>/platforms"
                        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                            "${_qt_minimal_plugin}"
                            "$<TARGET_FILE_DIR:${target_name}>/platforms/qminimal.dll"
                        COMMENT "Deploying Qt minimal platform for ${target_name}"
                        VERBATIM
                    )
                endif()
            endif()
            return()
        endif()

        if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
            set(qt_plugins_dir "$<$<CONFIG:Debug>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/Qt6/plugins>$<$<NOT:$<CONFIG:Debug>>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/Qt6/plugins>")
            set(qt_runtime_dir "$<$<CONFIG:Debug>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin>$<$<NOT:$<CONFIG:Debug>>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin>")
            add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND "${CMAKE_COMMAND}"
                    -DQT_PLUGINS_SOURCE=${qt_plugins_dir}
                    -DQT_PLUGINS_DEST=$<TARGET_FILE_DIR:${target_name}>
                    -DQT_RUNTIME_DIR=${qt_runtime_dir}
                    -DTARGET_RUNTIME_DIR=$<TARGET_FILE_DIR:${target_name}>
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/deploy_openssl_runtime.cmake"
                COMMENT "Copying Qt runtime plugins for ${target_name}"
                USES_TERMINAL
                VERBATIM
            )

        else()
            find_program(WINDEPLOYQT_EXECUTABLE NAMES windeployqt windeployqt6)
        endif()

        if(NOT DEFINED VCPKG_INSTALLED_DIR AND WINDEPLOYQT_EXECUTABLE)
            get_filename_component(_qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
            add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND "${CMAKE_COMMAND}"
                    -DWINDEPLOYQT_EXECUTABLE=${WINDEPLOYQT_EXECUTABLE}
                    -DTARGET_FILE=$<TARGET_FILE:${target_name}>
                    -DTARGET_FILE_DIR=$<TARGET_FILE_DIR:${target_name}>
                    -DQT_PREFIX=${_qt_prefix}
                    -DDEPLOY_MODE=$<$<CONFIG:Debug>:--debug>$<$<NOT:$<CONFIG:Debug>>:--release>
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/deploy_qt_runtime.cmake"
                COMMENT "Deploying Qt runtime plugins for ${target_name}"
                VERBATIM
            )
        elseif(NOT DEFINED VCPKG_INSTALLED_DIR)
            message(WARNING "windeployqt was not found; ${target_name} may fail to start without Qt plugins in the output directory.")
        endif()

        # The non-vcpkg Qt deployment normally omits the headless platform
        # plugin used by the test suite, so copy it when available.
        if(DEFINED Qt6_DIR)
            get_filename_component(_qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
            set(_qt_minimal_plugin "${_qt_prefix}/plugins/platforms/qminimal.dll")
            if(EXISTS "${_qt_minimal_plugin}")
                add_custom_command(TARGET ${target_name} POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E make_directory
                        "$<TARGET_FILE_DIR:${target_name}>/platforms"
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        "${_qt_minimal_plugin}"
                        "$<TARGET_FILE_DIR:${target_name}>/platforms/qminimal.dll"
                    COMMENT "Deploying Qt minimal platform for ${target_name}"
                    VERBATIM
                )
            endif()
        endif()

        set(_openssl_runtime_dir "")
        if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
            set(_openssl_runtime_dir "$<$<CONFIG:Debug>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin>$<$<NOT:$<CONFIG:Debug>>:${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin>")
        elseif(DEFINED Qt6_DIR)
            get_filename_component(_qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
            set(_openssl_runtime_dir "${_qt_prefix}/bin")
        endif()

        if(_openssl_runtime_dir)
            add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND "${CMAKE_COMMAND}"
                    -DOPENSSL_RUNTIME_DIR=${_openssl_runtime_dir}
                    -DTARGET_RUNTIME_DIR=$<TARGET_FILE_DIR:${target_name}>
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/deploy_openssl_runtime.cmake"
                COMMENT "Copying OpenSSL runtime DLLs for ${target_name}"
                VERBATIM
            )
        else()
            message(WARNING "OpenSSL runtime DLLs were not found; Qt HTTPS requests may fail if the OpenSSL TLS backend is deployed without libssl/libcrypto.")
        endif()
    endfunction()
else()
    function(lzy_add_qt_windows_deploy target_name)
    endfunction()
endif()

# Set global CMake properties for AUTOMOC, AUTOUIC, AUTORCC
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
# CMake's optional compiler-predefines probe can fail with EPERM on Windows
# when the MinGW compiler is launched through libuv. Qt's moc receives the
# target compile definitions directly, so the generated predefines header is
# not required for this project.
set(CMAKE_AUTOMOC_COMPILER_PREDEFINES OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/version.h.in
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/version.h
    @ONLY
)

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/LzyDownloader.rc.in
    ${CMAKE_CURRENT_BINARY_DIR}/LzyDownloader.rc
    @ONLY
)

# Define LzyAppLib static library
add_library(LzyAppLib STATIC
    src/core/AppUpdater.cpp
    src/core/ArchiveManager.cpp
    src/core/ArtworkNormalizer.cpp
    src/core/BaseBinaryUpdater.cpp
    src/core/ConfigManager.cpp
    src/core/GalleryFiles.cpp
    src/core/GalleryFiles.h
    src/core/DownloadFinalizer.cpp
    src/core/DynamicRateLimitProxy.cpp
    src/core/DynamicRateLimitProxy.h
    src/core/FileReplacement.cpp
    src/core/GlobalDownloadLimiter.cpp
    src/core/DownloadManager.cpp
    src/core/DownloadManagerPivot.cpp
    src/core/DownloadManagerControls.cpp
    src/core/DownloadManagerEnqueue.cpp
    src/core/DownloadManagerExecution.cpp
    src/core/DownloadManagerPlaylist.cpp
    src/core/DownloadManagerWorkers.cpp
    src/core/DownloadQueueManager.cpp
    src/core/DownloadQueueManagerCleanup.cpp
    src/core/DownloadQueueManagerRecovery.cpp
    src/core/DownloadQueueState.cpp
    src/core/DownloadTempCleanup.cpp
    src/core/DiagnosticTail.h
    src/core/YtDlpDiagnostics.h
    src/core/GalleryDlArgsBuilder.cpp
    src/core/GalleryDlWorker.cpp
    src/core/LocalApiServer.cpp
    src/core/MetadataEmbedder.cpp
    src/core/PlaylistExpansionParser.cpp
    src/core/PlaylistExpansionWorker.cpp
    src/core/PlaylistRangeDialog.cpp
    src/core/ProcessUtils.cpp
    src/core/PowerInhibitor.cpp
    src/core/ProcessDiagnostics.cpp
    src/core/RuntimeCoordinator.cpp
    src/core/SortingManager.cpp
    src/core/StartupWorker.cpp
    src/core/SystemPackageUpdateChecker.cpp
    src/core/UrlValidator.cpp
    src/core/YtDlpArgsBuilder.cpp
    src/core/YtDlpWorker.cpp
    src/core/YtDlpWorkerDiagnostics.cpp
    src/core/YtDlpWorkerFfmpegDiagnostics.cpp
    src/core/YtDlpWorkerOutput.cpp
    src/core/YtDlpWorkerProcess.cpp
    src/core/YtDlpWorkerProcessHelpers.h
    src/core/YtDlpWorkerInfoJson.cpp
    src/core/YtDlpWorkerProcessOutput.cpp
    src/core/YtDlpWorkerProgress.cpp
    src/core/YtDlpWorkerTransfers.cpp
    src/integration/BrowserCookieFile.cpp
    src/integration/LocalApiEndpoint.h
    src/integration/BrowserNativeHostRegistration.cpp
    src/core/download_pipeline/Aria2DownloadWorker.cpp
    src/core/download_pipeline/Aria2RpcClient.cpp
    src/core/download_pipeline/FfmpegMuxer.cpp
    src/core/download_pipeline/YtDlpDownloadInfoExtractor.cpp
    src/utils/BinaryFinder.cpp
    src/utils/BrowserUtils.cpp
    src/utils/ExtractorJsonParser.cpp
    src/utils/LogManager.cpp
    src/utils/UrlUtils.cpp
    src/ui/ActiveDownloadsTab.cpp
    src/ui/AdvancedSettingsTab.cpp
    src/ui/CoordinatorWindowActivation.cpp
    src/ui/DownloadHistoryList.cpp
    src/ui/DownloadHistoryList.h
    src/ui/DownloadHistoryTab.cpp
    src/ui/DownloadHistoryThumbnailPath.h
    src/ui/DownloadThumbnailCache.h
    src/ui/DownloadHistoryStorage.cpp
    src/ui/DownloadItemWidget.cpp
    src/ui/DownloadItemWidgetIcons.h
    src/ui/DownloadItemWidgetProgress.cpp
    src/ui/DownloadSectionsDialog.cpp
    src/ui/FormatSelectionDialog.cpp
    src/ui/MainWindow.cpp
    src/ui/MainWindowConnections.cpp
    src/ui/MainWindowDownloadConnections.cpp
    src/ui/MainWindowDownloadRequestConnections.cpp
    src/ui/MainWindowStartupConnections.cpp
    src/ui/MainWindowDiscord.cpp
    src/ui/MainWindowDownloads.cpp
    src/ui/MainWindowUi.cpp
    src/ui/MainWindowUiBuilder.cpp
    src/ui/MissingBinariesDialog.cpp
    src/ui/RuntimeSelectionDialog.cpp
    src/ui/SortingRuleDialog.cpp
    src/ui/SortingTab.cpp
    src/ui/StartTab.cpp
    src/ui/StartTabUiBuilder.cpp
    src/ui/SupportedSitesDialog.cpp
    src/ui/ToggleSwitch.cpp
    src/ui/advanced_settings/AudioSettingsPage.cpp
    src/ui/advanced_settings/AuthenticationPage.cpp
    src/ui/advanced_settings/BinariesPage.cpp
    src/ui/advanced_settings/ConfigurationPage.cpp
    src/ui/advanced_settings/DownloadOptionsPage.cpp
    src/ui/advanced_settings/LivestreamSettingsPage.cpp
    src/ui/advanced_settings/MetadataPage.cpp
    src/ui/advanced_settings/OutputTemplatesPage.cpp
    src/ui/advanced_settings/SubtitlesPage.cpp
    src/ui/advanced_settings/VideoSettingsPage.cpp
    src/ui/start_tab/StartTabCommandPreviewUpdater.cpp
    src/ui/start_tab/StartTabDownloadActions.cpp
    src/ui/start_tab/StartTabUrlHandler.cpp
)

target_include_directories(LzyAppLib PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/download_pipeline
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/advanced_settings
    ${CMAKE_CURRENT_SOURCE_DIR}/src/ui/start_tab
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(LzyAppLib PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Sql
    Qt6::Concurrent
)

if(LZY_BROWSER_EXTENSION_ID)
    target_compile_definitions(LzyAppLib PRIVATE
        LZY_BROWSER_EXTENSION_ID=${LZY_BROWSER_EXTENSION_ID}
    )
endif()

if(UNIX AND NOT APPLE)
    target_link_libraries(LzyAppLib PRIVATE Qt6::DBus)
elseif(APPLE)
    find_library(LZY_IOKIT_FRAMEWORK IOKit REQUIRED)
    target_link_libraries(LzyAppLib PRIVATE "${LZY_IOKIT_FRAMEWORK}")
endif()

# Main application executable
add_executable(LzyDownloader
    WIN32
    main.cpp
    src/ui/resources.qrc
)

if(WIN32)
    target_sources(LzyDownloader PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/LzyDownloader.rc)
endif()

if(APPLE)
    set_target_properties(LzyDownloader PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "LzyDownloader"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.lzydownloader.app"
        MACOSX_BUNDLE_BUNDLE_VERSION "${LZY_APP_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${LZY_VERSION_BASE}"
    )
endif()

target_link_libraries(LzyDownloader PRIVATE
    LzyAppLib
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Sql
)
lzy_add_qt_windows_deploy(LzyDownloader)

# Chrome launches this console executable through its native-messaging
# manifest. It deliberately contains only the localhost bridge; all download
# behavior remains owned by LzyDownloader and its Local API.
add_executable(LzyDownloaderBrowserHost
    src/integration/BrowserNativeMessagingHost.cpp
    src/integration/BrowserCookieFile.cpp
)
target_link_libraries(LzyDownloaderBrowserHost PRIVATE
    Qt6::Core
    Qt6::Network
)
lzy_add_qt_windows_deploy(LzyDownloaderBrowserHost)
add_dependencies(LzyDownloader LzyDownloaderBrowserHost)

if(MSVC)
    target_compile_options(LzyAppLib PRIVATE /FS /MP)
    target_compile_options(LzyDownloader PRIVATE /FS /MP)
    target_compile_options(LzyDownloaderBrowserHost PRIVATE /FS /MP)
endif()

add_custom_command(TARGET LzyDownloader POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/extractors_yt-dlp.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/extractors_gallery-dl.json"
    "$<TARGET_FILE_DIR:LzyDownloader>"
    COMMENT "Copying extractor lists to output directory"
)

add_custom_target(LzyHeadlessTests)

function(lzy_add_test target_name source_file)
    add_executable(${target_name} tests/BaseTest.cpp ${source_file})
    
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core
    )
    
    target_link_libraries(${target_name} PRIVATE
        LzyAppLib
        Qt6::Test Qt6::Core Qt6::Network Qt6::Sql Qt6::Widgets Qt6::Concurrent
    )
    
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /FS)
    endif()
    
    lzy_add_qt_windows_deploy(${target_name})
    add_test(NAME ${target_name} COMMAND ${target_name})
    add_dependencies(LzyHeadlessTests ${target_name})
    # Qt's vcpkg MinGW builds provide the headless qminimal plugin, whereas
    # qoffscreen is not consistently packaged. minimal also supports QWidget
    # tests without requiring a display server.
    set_tests_properties(${target_name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=minimal"
    )
endfunction()

add_executable(LzyTestFakeYtDlp tests/FakeYtDlp.cpp)
set_target_properties(LzyTestFakeYtDlp PROPERTIES
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)

lzy_add_test(TestYtDlpArgsBuilder tests/TestYtDlpArgsBuilder.cpp)
lzy_add_test(TestArtworkNormalizer tests/TestArtworkNormalizer.cpp)
lzy_add_test(TestYtDlpWorker tests/TestYtDlpWorker.cpp)
lzy_add_test(TestEndToEnd tests/TestEndToEnd.cpp)
lzy_add_test(TestArchiveManager tests/TestArchiveManager.cpp)
lzy_add_test(TestConfigManager tests/TestConfigManager.cpp)
lzy_add_test(TestLocalApiServer tests/TestLocalApiServer.cpp)
lzy_add_test(TestRuntimeCoordinator tests/TestRuntimeCoordinator.cpp)
lzy_add_test(TestCoordinatorWindowActivation tests/TestCoordinatorWindowActivation.cpp)
lzy_add_test(TestBrowserCookieFile tests/TestBrowserCookieFile.cpp)
lzy_add_test(TestUrlValidator tests/TestUrlValidator.cpp)
lzy_add_test(TestSortingManager tests/TestSortingManager.cpp)
lzy_add_test(TestUIWidgets tests/TestUIWidgets.cpp)
target_sources(TestUIWidgets PRIVATE tests/TestDownloadItemWidgetPivot.cpp)
lzy_add_test(TestDownloadHistoryThumbnails tests/TestDownloadHistoryThumbnails.cpp)
lzy_add_test(TestProcessUtils tests/TestProcessUtils.cpp)
lzy_add_test(TestPlaylistRangeDialog tests/TestPlaylistRangeDialog.cpp)
lzy_add_test(TestDownloadManager tests/TestDownloadManager.cpp)
target_sources(TestDownloadManager PRIVATE tests/TestDownloadManagerPivot.cpp)
add_custom_command(TARGET TestDownloadManager POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/extractors_yt-dlp.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/extractors_gallery-dl.json"
    "$<TARGET_FILE_DIR:TestDownloadManager>"
    COMMENT "Copying extractor lists for DownloadManager pivot tests"
)
lzy_add_test(TestGalleryDlArgsBuilder tests/TestGalleryDlArgsBuilder.cpp)
lzy_add_test(TestPlaylistExpansionParser tests/TestPlaylistExpansionParser.cpp)
lzy_add_test(TestPlaylistRetry tests/TestPlaylistRetry.cpp)
lzy_add_test(TestDownloadQueueState tests/TestDownloadQueueState.cpp)
lzy_add_test(TestDownloadQueueManager tests/TestDownloadQueueManager.cpp)
lzy_add_test(TestFileReplacement tests/TestFileReplacement.cpp)
lzy_add_test(TestDownloadTempCleanup tests/TestDownloadTempCleanup.cpp)
lzy_add_test(TestPowerInhibitor tests/TestPowerInhibitor.cpp)
lzy_add_test(TestDynamicRateLimitProxy tests/TestDynamicRateLimitProxy.cpp)
lzy_add_test(TestGlobalDownloadLimiter tests/TestGlobalDownloadLimiter.cpp)
lzy_add_test(TestStartupWorker tests/TestStartupWorker.cpp)
lzy_add_test(TestLinuxBinaryUpdates tests/TestLinuxBinaryUpdates.cpp)
lzy_add_test(TestVersioning tests/TestVersioning.cpp)
add_dependencies(TestDownloadManager LzyTestFakeYtDlp)
add_dependencies(TestPlaylistRetry LzyTestFakeYtDlp)
add_dependencies(TestUrlValidator LzyTestFakeYtDlp)
set_tests_properties(TestDownloadManager PROPERTIES TIMEOUT 75)
set_tests_properties(TestEndToEnd PROPERTIES TIMEOUT 75)
