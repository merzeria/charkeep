cmake_minimum_required(VERSION 3.21)
project(charkeep LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The tests use a fake sheet.py written as a shell script, so they run on
# Linux; the Windows build checks sheet.py with its bundled Python instead.
if(WIN32)
  option(CHARKEEP_TESTS "Build the tests" OFF)
else()
  option(CHARKEEP_TESTS "Build the tests" ON)
endif()

# Packages (AUR, Flatpak) are updated by their package manager, so they build
# without asking GitHub for new versions; the Windows zip asks.
option(CHARKEEP_UPDATE_CHECK "Say when a newer release is on GitHub" ON)

# The file chooser is xdg-desktop-portal over D-Bus on Linux, and Windows'
# own dialog there.
set(charkeep_qt Core Gui Network Qml Quick QuickControls2 Svg)
if(NOT WIN32)
  list(APPEND charkeep_qt DBus)
endif()
if(CHARKEEP_TESTS)
  list(APPEND charkeep_qt Test)
endif()
find_package(Qt6 6.6 REQUIRED COMPONENTS ${charkeep_qt})

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB charkeep_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM charkeep_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
if(WIN32)
  list(REMOVE_ITEM charkeep_sources ${CMAKE_SOURCE_DIR}/src/portalfilepicker.cpp ${CMAKE_SOURCE_DIR}/src/portalfilepicker.h)
else()
  list(REMOVE_ITEM charkeep_sources ${CMAKE_SOURCE_DIR}/src/winfilepicker.cpp ${CMAKE_SOURCE_DIR}/src/winfilepicker.h)
endif()
add_library(charkeep_core STATIC ${charkeep_sources})
target_include_directories(charkeep_core PUBLIC src)
list(TRANSFORM charkeep_qt PREPEND Qt6:: OUTPUT_VARIABLE charkeep_qt_targets)
list(REMOVE_ITEM charkeep_qt_targets Qt6::Test)
target_link_libraries(charkeep_core PUBLIC ${charkeep_qt_targets})
if(NOT CHARKEEP_UPDATE_CHECK)
  target_compile_definitions(charkeep_core PRIVATE CHARKEEP_NO_UPDATE_CHECK)
endif()
if(WIN32)
  target_link_libraries(charkeep_core PUBLIC ole32 shell32 uuid)
  target_compile_definitions(charkeep_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()
if(MSVC)
  target_compile_options(charkeep_core PUBLIC /W3 /utf-8 /permissive-)
else()
  target_compile_options(charkeep_core PUBLIC -Wall -Wextra)
endif()

# The version is the release's tag: given by the release build, or the
# newest v* tag before this commit. Unknown (and no update notice) without
# either. Configuring again after each commit keeps it current.
set(CHARKEEP_VERSION "" CACHE STRING "The version, such as 1.8.0; from git when empty")
set(charkeep_version "${CHARKEEP_VERSION}")
if(charkeep_version STREQUAL "" AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
  find_package(Git QUIET)
  if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --match "v[0-9]*" --abbrev=0
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE charkeep_version
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endif()
  if(EXISTS "${CMAKE_SOURCE_DIR}/.git/logs/HEAD")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/.git/logs/HEAD")
  endif()
endif()
string(REGEX REPLACE "^v" "" charkeep_version "${charkeep_version}")
if(NOT charkeep_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  set(charkeep_version "")
endif()
message(STATUS "Character Keeper version: ${charkeep_version}")

if(WIN32)
  # A window app, without a console, with the icon Explorer shows.
  # Inter is bundled for Windows, whose own UI font doesn't suit the app.
  add_executable(charkeep WIN32 src/main.cpp src/resources.qrc src/fonts.qrc share/charkeep.rc)
else()
  add_executable(charkeep src/main.cpp src/resources.qrc)
endif()
target_compile_definitions(charkeep PRIVATE CHARKEEP_VERSION="${charkeep_version}")
target_link_libraries(charkeep PRIVATE charkeep_core)

if(CHARKEEP_TESTS)
# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(charkeep_tests tests/charkeep_tests.cpp src/resources.qrc)
target_link_libraries(charkeep_tests PRIVATE charkeep_core Qt6::Test)
add_test(NAME charkeep_tests COMMAND charkeep_tests)
set_tests_properties(charkeep_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# sheet.py's wiki parsing and level-up arithmetic, without network or PDFs.
find_program(PYTHON3 python3 REQUIRED)
add_test(NAME sheet_tests COMMAND ${PYTHON3} -I ${CMAKE_SOURCE_DIR}/tests/test_sheet.py)
endif()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
if(NOT WIN32)
include(GNUInstallDirs)
install(TARGETS charkeep RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/charkeep.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# The .charkeep file type; the package's hooks (or update-mime-database) take it in.
install(FILES share/charkeep-mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages RENAME charkeep.xml)
install(FILES share/charkeep.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/charkeep)
endif()
