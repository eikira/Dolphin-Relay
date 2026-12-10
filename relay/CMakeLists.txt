# Dolphin-Relay: a netplay room without emulation.
if(WIN32)
  # Dolphin ships its own Qt for Windows.
  set(DOLPHIN_QT_ROOT "${CMAKE_SOURCE_DIR}/Externals/Qt/Qt6.8.3/x64")
  set(DOLPHIN_QT_HOST_ROOT "${DOLPHIN_QT_ROOT}")
  set(DOLPHIN_QT_TARGET_SPEC "win32-msvc")
  list(APPEND CMAKE_PREFIX_PATH "${DOLPHIN_QT_ROOT}")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_library(relaycore STATIC RelayCore.cpp)
target_link_libraries(relaycore PUBLIC core uicommon discio common)

# The control page is compiled into the program.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt" RELAY_VERSION LIMIT_COUNT 1)
add_custom_command(
  OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/DolphinRelay/WebPage.h"
  COMMAND "${CMAKE_COMMAND}" "-DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/web/index.html"
          "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/DolphinRelay/WebPage.h"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/embed.cmake"
  DEPENDS web/index.html embed.cmake)

add_executable(dolphin-relay Main.cpp HostStubs.cpp Web.cpp Users.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/DolphinRelay/WebPage.h")
target_include_directories(dolphin-relay PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(dolphin-relay PRIVATE RELAY_VERSION="${RELAY_VERSION}")
target_link_libraries(dolphin-relay PRIVATE relaycore Qt6::Widgets enet::enet)

add_executable(relay-test EXCLUDE_FROM_ALL Test.cpp HostStubs.cpp)
target_link_libraries(relay-test PRIVATE relaycore)

foreach(target dolphin-relay relay-test)
  set_target_properties(${target} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/Binaries)
  # core and uicommon need each other; list them again for single-pass linkers.
  target_link_libraries(${target} PRIVATE $<TARGET_FILE:uicommon> $<TARGET_FILE:core>)
endforeach()

if(WIN32)
  set_target_properties(dolphin-relay PROPERTIES OUTPUT_NAME Dolphin-Relay WIN32_EXECUTABLE TRUE)
  target_link_options(dolphin-relay PRIVATE /ENTRY:mainCRTStartup)
  target_sources(dolphin-relay PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/relay.manifest)
  target_sources(relay-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/relay.manifest)

  get_target_property(MOC_LOCATION Qt6::moc IMPORTED_LOCATION)
  get_filename_component(QT_BINARY_DIRECTORY "${MOC_LOCATION}" DIRECTORY)
  find_program(WINDEPLOYQT_EXE windeployqt HINTS "${QT_BINARY_DIRECTORY}" REQUIRED)
  find_program(QTPATHS_EXE NAMES qtpaths6 qtpaths HINTS "${QT_BINARY_DIRECTORY}" REQUIRED)
  configure_file(../DolphinQt/target_qt.conf.in "${CMAKE_BINARY_DIR}/target_qt.conf" @ONLY)
  configure_file(../DolphinQt/qtpaths.bat.in "${CMAKE_BINARY_DIR}/qtpaths.bat" @ONLY)
  add_custom_command(TARGET dolphin-relay POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E env PATH="${QT_BINARY_DIRECTORY}"
            "${WINDEPLOYQT_EXE}" --qtpaths="${CMAKE_BINARY_DIR}/qtpaths.bat" --release
            --no-translations --no-compiler-runtime --no-system-d3d-compiler
            --no-system-dxc-compiler --no-opengl-sw "$<TARGET_FILE:dolphin-relay>")
endif()

if(MSVC)
  # Dolphin treats warnings as errors; do not fail the relay over harmless ones.
  foreach(target relaycore dolphin-relay relay-test)
    target_compile_options(${target} PRIVATE /WX-)
  endforeach()
endif()
