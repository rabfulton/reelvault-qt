cmake_minimum_required(VERSION 3.16)
project(reelvault-qt VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)

option(BUILD_TESTING "Build unit tests" ON)

add_library(reelvault_core STATIC
    src/models.h
    src/utils.h
    src/utils.cpp
    src/config.h
    src/config.cpp
    src/database.h
    src/database.cpp
    src/scanner.h
    src/scanner.cpp
    src/scraper.h
    src/scraper.cpp
    src/player.h
    src/player.cpp
)

target_include_directories(reelvault_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(reelvault_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Network
        PkgConfig::SQLITE3
)

add_executable(reelvault-qt
    src/main.cpp
    src/theme.h
    src/theme.cpp
    src/poster_loader.h
    src/poster_loader.cpp
    src/film_model.h
    src/film_model.cpp
    src/poster_delegate.h
    src/poster_delegate.cpp
    src/filter_bar.h
    src/filter_bar.cpp
    src/detail_dialog.h
    src/detail_dialog.cpp
    src/match_dialog.h
    src/match_dialog.cpp
    src/settings_dialog.h
    src/settings_dialog.cpp
    src/import_dialog.h
    src/import_dialog.cpp
    src/main_window.h
    src/main_window.cpp
    resources/resources.qrc
)

target_link_libraries(reelvault-qt
    PRIVATE
        reelvault_core
)

target_compile_options(reelvault_core PRIVATE -Wall -Wextra)
target_compile_options(reelvault-qt PRIVATE -Wall -Wextra)

include(GNUInstallDirs)
install(TARGETS reelvault-qt RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/reelvault-qt.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/icons/reelvault-qt.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

if(BUILD_TESTING)
    find_package(Qt6 COMPONENTS Test QUIET)
    if(Qt6Test_FOUND)
        enable_testing()
        add_executable(test_reelvault
            tests/test_reelvault.cpp
            src/theme.h
            src/theme.cpp
            src/poster_loader.h
            src/poster_loader.cpp
            src/film_model.h
            src/film_model.cpp
            src/poster_delegate.h
            src/poster_delegate.cpp
            src/filter_bar.h
            src/filter_bar.cpp
            src/detail_dialog.h
            src/detail_dialog.cpp
            src/match_dialog.h
            src/match_dialog.cpp
            src/settings_dialog.h
            src/settings_dialog.cpp
            src/import_dialog.h
            src/import_dialog.cpp
            src/main_window.h
            src/main_window.cpp
            resources/resources.qrc
        )
        target_link_libraries(test_reelvault
            PRIVATE
                reelvault_core
                Qt6::Test
        )
        target_compile_options(test_reelvault PRIVATE -Wall -Wextra)
        add_test(NAME test_reelvault COMMAND test_reelvault)
        set_tests_properties(test_reelvault PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()
