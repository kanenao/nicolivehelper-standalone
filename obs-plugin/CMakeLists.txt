cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for OBS dock integration" ON)
option(ENABLE_QT "Use Qt widgets for the OBS dock" ON)

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
find_package(obs-frontend-api REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)

target_link_libraries(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    OBS::libobs
    OBS::obs-frontend-api
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
)

if(WIN32)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE sapi ole32)
endif()

target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin-main.cpp
    src/info-dock.cpp
    src/info-dock.hpp
    src/info-data-service.cpp
    src/info-data-service.hpp
    src/live-info-state.cpp
    src/live-info-state.hpp
    src/program-scheduler.cpp
    src/program-scheduler.hpp
    src/nico-protocol.cpp
    src/nico-protocol.hpp
    src/nico-live-client.cpp
    src/nico-live-client.hpp
    src/nico-watch-socket.cpp
    src/nico-watch-socket.hpp
    src/video-request-queue.cpp
    src/video-request-queue.hpp
    src/comment-speech-service.cpp
    src/comment-speech-service.hpp
    src/info-overlay-source.cpp
)

set_target_properties(
  ${CMAKE_PROJECT_NAME}
  PROPERTIES
    AUTOMOC ON
    AUTOUIC ON
    AUTORCC ON
)

set_target_properties_plugin(
  ${CMAKE_PROJECT_NAME}
  PROPERTIES
    OUTPUT_NAME ${_name}
)


include(CTest)
if(BUILD_TESTING)
  add_executable(
    info-data-parser-test
    tests/info-data-parser-test.cpp
    src/info-data-service.cpp
    src/info-data-service.hpp
    src/live-info-state.cpp
    src/live-info-state.hpp
  )
  set_target_properties(info-data-parser-test PROPERTIES AUTOMOC ON)
  target_link_libraries(
    info-data-parser-test
    PRIVATE
      Qt6::Core
      Qt6::Network
  )
  target_include_directories(info-data-parser-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  if(WIN32)
    add_custom_command(
      TARGET info-data-parser-test
      POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_RUNTIME_DLLS:info-data-parser-test>
        $<TARGET_FILE_DIR:info-data-parser-test>
      COMMAND_EXPAND_LISTS
    )
  endif()
  add_test(NAME info-data-parser-test COMMAND info-data-parser-test)

  add_executable(
    program-scheduler-test
    tests/program-scheduler-test.cpp
    src/program-scheduler.cpp
    src/program-scheduler.hpp
  )
  target_link_libraries(program-scheduler-test PRIVATE Qt6::Core)
  target_include_directories(
    program-scheduler-test
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  add_test(NAME program-scheduler-test COMMAND program-scheduler-test)

  add_executable(
    nico-protocol-test
    tests/nico-protocol-test.cpp
    src/nico-protocol.cpp
    src/nico-protocol.hpp
  )
  target_link_libraries(nico-protocol-test PRIVATE Qt6::Core)
  target_include_directories(nico-protocol-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  add_test(NAME nico-protocol-test COMMAND nico-protocol-test)

  add_executable(
    video-request-queue-test
    tests/video-request-queue-test.cpp
    src/video-request-queue.cpp
    src/video-request-queue.hpp
  )
  target_link_libraries(video-request-queue-test PRIVATE Qt6::Core Qt6::Network)
  target_include_directories(video-request-queue-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  add_test(NAME video-request-queue-test COMMAND video-request-queue-test)
  add_executable(broadcast-program-test tests/broadcast-program-test.cpp)
  target_include_directories(broadcast-program-test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  add_test(NAME broadcast-program-test COMMAND broadcast-program-test)
endif()
