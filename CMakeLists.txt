cmake_minimum_required(VERSION 3.21)
project(omasheet LANGUAGES CXX)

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
  option(OMASHEET_TESTS "Build the tests" OFF)
else()
  option(OMASHEET_TESTS "Build the tests" ON)
endif()

# The file chooser is xdg-desktop-portal over D-Bus on Linux, and Windows'
# own dialog there.
set(omasheet_qt Core Gui Network Qml Quick QuickControls2 Svg)
if(NOT WIN32)
  list(APPEND omasheet_qt DBus)
endif()
if(OMASHEET_TESTS)
  list(APPEND omasheet_qt Test)
endif()
find_package(Qt6 REQUIRED COMPONENTS ${omasheet_qt})

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omasheet_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omasheet_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
if(WIN32)
  list(REMOVE_ITEM omasheet_sources ${CMAKE_SOURCE_DIR}/src/portalfilepicker.cpp ${CMAKE_SOURCE_DIR}/src/portalfilepicker.h)
else()
  list(REMOVE_ITEM omasheet_sources ${CMAKE_SOURCE_DIR}/src/winfilepicker.cpp ${CMAKE_SOURCE_DIR}/src/winfilepicker.h)
endif()
add_library(omasheet_core STATIC ${omasheet_sources})
target_include_directories(omasheet_core PUBLIC src)
list(TRANSFORM omasheet_qt PREPEND Qt6:: OUTPUT_VARIABLE omasheet_qt_targets)
list(REMOVE_ITEM omasheet_qt_targets Qt6::Test)
target_link_libraries(omasheet_core PUBLIC ${omasheet_qt_targets})
if(WIN32)
  target_link_libraries(omasheet_core PUBLIC ole32 shell32 uuid)
  target_compile_definitions(omasheet_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
endif()
if(MSVC)
  target_compile_options(omasheet_core PUBLIC /W3 /utf-8 /permissive-)
else()
  target_compile_options(omasheet_core PUBLIC -Wall -Wextra)
endif()

# The version is the release's tag: given by the release build, or the
# newest v* tag before this commit. Unknown (and no update notice) without
# either. Configuring again after each commit keeps it current.
set(OMASHEET_VERSION "" CACHE STRING "The version, such as 1.8.0; from git when empty")
set(omasheet_version "${OMASHEET_VERSION}")
if(omasheet_version STREQUAL "" AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
  find_package(Git QUIET)
  if(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" describe --tags --match "v[0-9]*" --abbrev=0
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE omasheet_version
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  endif()
  if(EXISTS "${CMAKE_SOURCE_DIR}/.git/logs/HEAD")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/.git/logs/HEAD")
  endif()
endif()
string(REGEX REPLACE "^v" "" omasheet_version "${omasheet_version}")
if(NOT omasheet_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  set(omasheet_version "")
endif()
message(STATUS "Omasheet version: ${omasheet_version}")

if(WIN32)
  # A window app, without a console, with the icon Explorer shows.
  # Inter is bundled for Windows, whose own UI font doesn't suit the app.
  add_executable(omasheet WIN32 src/main.cpp src/resources.qrc src/fonts.qrc share/omasheet.rc)
else()
  add_executable(omasheet src/main.cpp src/resources.qrc)
endif()
target_compile_definitions(omasheet PRIVATE OMASHEET_VERSION="${omasheet_version}")
target_link_libraries(omasheet PRIVATE omasheet_core)

if(OMASHEET_TESTS)
# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(omasheet_tests tests/omasheet_tests.cpp src/resources.qrc)
target_link_libraries(omasheet_tests PRIVATE omasheet_core Qt6::Test)
add_test(NAME omasheet_tests COMMAND omasheet_tests)
set_tests_properties(omasheet_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# sheet.py's wiki parsing and level-up arithmetic, without network or PDFs.
find_program(PYTHON3 python3 REQUIRED)
add_test(NAME sheet_tests COMMAND ${PYTHON3} -I ${CMAKE_SOURCE_DIR}/tests/test_sheet.py)
endif()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
if(NOT WIN32)
include(GNUInstallDirs)
install(TARGETS omasheet RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omasheet.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# The .omasheet file type; the package's hooks (or update-mime-database) take it in.
install(FILES share/omasheet-mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages RENAME omasheet.xml)
install(FILES share/omasheet.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omasheet)
endif()
