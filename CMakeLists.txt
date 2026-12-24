cmake_minimum_required(VERSION 3.16)
project(bless-qt VERSION 0.6.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(BLESS_BUILD_TESTS "Build the test suite" ON)

# Qt 6 is preferred. Configure with -DBLESS_QT_VERSION=5 to use Qt 5 instead.
set(BLESS_QT_VERSION "" CACHE STRING "Major version of Qt to use (5, 6 or empty)")
if(BLESS_QT_VERSION)
    set(QT Qt${BLESS_QT_VERSION})
else()
    find_package(Qt6 COMPONENTS Widgets QUIET)
    if(Qt6_FOUND)
        set(QT Qt6)
    else()
        set(QT Qt5)
    endif()
endif()
find_package(${QT} 5.15 COMPONENTS Widgets REQUIRED)
message(STATUS "Using Qt ${${QT}_VERSION}")

if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra)
endif()
add_compile_definitions(QT_NO_CAST_FROM_ASCII QT_NO_CAST_TO_ASCII QT_DEPRECATED_WARNINGS)

add_library(blesscore STATIC
    src/core/AsyncOperation.cpp
    src/core/Bitwise.cpp
    src/core/ByteBuffer.cpp
    src/core/Config.cpp
    src/core/Exporter.cpp
    src/core/Finder.cpp
    src/core/NumberFormat.cpp
    src/core/RawFile.cpp
    src/core/SaveOperation.cpp
    src/core/Segments.cpp
)
target_include_directories(blesscore PUBLIC src/core)
target_link_libraries(blesscore PUBLIC ${QT}::Core)

add_library(blessgui STATIC
    src/gui/Bars.cpp
    src/gui/ConversionTable.cpp
    src/gui/DocumentView.cpp
    src/gui/ExportDialog.cpp
    src/gui/HexLayout.cpp
    src/gui/HexView.cpp
    src/gui/Icons.cpp
    src/gui/LayoutDialog.cpp
    src/gui/MainWindow.cpp
    src/gui/MessageBoxes.cpp
    src/gui/PatternEdit.cpp
    src/gui/PreferencesDialog.cpp
    src/gui/ProgressRow.cpp
    src/gui/StatusBar.cpp
)
target_include_directories(blessgui PUBLIC src/gui)
target_link_libraries(blessgui PUBLIC blesscore ${QT}::Widgets)

# Not part of the library, because the linker would leave unreferenced resources out.
add_executable(bless-qt WIN32 src/gui/main.cpp resources/bless.qrc)
target_compile_definitions(bless-qt PRIVATE BLESS_VERSION="${PROJECT_VERSION}")
target_link_libraries(bless-qt PRIVATE blessgui)

include(GNUInstallDirs)
install(TARGETS bless-qt RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES resources/bless-qt.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/images/bless.png RENAME bless-qt.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/48x48/apps)
endif()

if(BLESS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
