# Copyright (c) 2026 Mikhail Grushinskiy

cmake_minimum_required(VERSION 3.25)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(VesselData LANGUAGES C CXX)
    include(CTest)
    include(../../cmake/network.cmake)
endif()
include(FetchContent)
if(NOT TARGET nlohmann_json::nlohmann_json)
    include(../../cmake/json.cmake)
endif()
FetchContent_Declare(ArduinoJson
    URL https://codeload.github.com/bblanchon/ArduinoJson/tar.gz/refs/tags/v7.4.3
    URL_HASH SHA256=a2a8a277fc3cd0404499199bf1468682ea3688f354be0eaf6af8648366911257)
# Keep the ranking hook in Mini's selector so recovery, pairing, history and
# event delivery all see the same receiver.
find_package(Git REQUIRED)
set(mini_patch "${GIT_EXECUTABLE}" apply --ignore-space-change
    "${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/mini-preferred-sources.patch")
# An offline source override bypasses FetchContent's patch step. Patch a
# build-local copy, leaving the supplied checkout and its build trees alone.
if(FETCHCONTENT_SOURCE_DIR_SIGNALK_MINI)
    set(mini_input "${FETCHCONTENT_SOURCE_DIR_SIGNALK_MINI}")
    set(FETCHCONTENT_SOURCE_DIR_SIGNALK_MINI "${CMAKE_CURRENT_BINARY_DIR}/mini-offline")
    set(nav_header src/signalk_mini/navigation.hpp)
    file(COPY "${mini_input}/CMakeLists.txt" "${mini_input}/LICENSE" "${mini_input}/cmake"
        "${mini_input}/modules" "${mini_input}/src" DESTINATION "${FETCHCONTENT_SOURCE_DIR_SIGNALK_MINI}")
    configure_file("${mini_input}/${nav_header}" "${FETCHCONTENT_SOURCE_DIR_SIGNALK_MINI}/${nav_header}" COPYONLY)
    execute_process(COMMAND ${mini_patch} WORKING_DIRECTORY "${FETCHCONTENT_SOURCE_DIR_SIGNALK_MINI}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
FetchContent_Declare(signalk_mini
    URL https://codeload.github.com/bareboat-necessities/signalk-mini/tar.gz/dbdab465e88c9094b9f3d49b21137e18319c02e7
    URL_HASH SHA256=ca16c0fc5594fda60c2faf97cfd943300c3f87dba750da76611840dfa9fbebe6
    PATCH_COMMAND ${mini_patch})
set(SIGNALK_MINI_JSON ON)
if(CURL_VERSION_STRING VERSION_GREATER_EQUAL "8.14" OR CURL_VERSION VERSION_GREATER_EQUAL "8.14")
    set(SIGNALK_MINI_CLIENT ON)
endif()
if(NOT WIN32)
    set(SIGNALK_MINI_TRANSPORT ON)
endif()
FetchContent_MakeAvailable(ArduinoJson signalk_mini)

add_library(VesselDataService STATIC replay/journal.cpp replay/player.cpp traffic/feed.cpp history/series.cpp diagnostics/probe.cpp config/preferences.cpp service.cpp events/mailbox.cpp simulation/demo.cpp
    navigation/heading.cpp connections/serial.cpp connections/gpsd/input.cpp connections/gpsd/watch.cpp connections/registry.cpp)
if(WIN32)
    # Conda provides libevent headers and libraries without the vcpkg CMake config.
    find_path(EVENT_HEADERS event2/event.h REQUIRED)
    find_library(EVENT_LIB NAMES event_core event libevent REQUIRED)
    target_include_directories(VesselDataService PRIVATE "${signalk_mini_SOURCE_DIR}/modules/async-event-loop/src" "${EVENT_HEADERS}")
    target_link_libraries(VesselDataService PRIVATE "${EVENT_LIB}" ws2_32)
else()
    target_link_libraries(VesselDataService PRIVATE SignalKMini::transport)
endif()
target_link_libraries(VesselDataService PRIVATE SignalKMini::nmea0183 SignalKMini::ubx)
if(TARGET SignalKMini::client)
    target_link_libraries(VesselDataService PRIVATE SignalKMini::client)
    target_compile_definitions(VesselDataService PRIVATE VESSEL_SIGNALK)
endif()
target_compile_features(VesselDataService PUBLIC cxx_std_20)
target_include_directories(VesselDataService PUBLIC ..)
target_link_libraries(VesselDataService PUBLIC SignalKMini::store Threads::Threads
    PRIVATE nlohmann_json::nlohmann_json SignalKMini::gpsd helm-network CURL::libcurl)
if(BUILD_TESTING)
    set(tests "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/vessel_data")
    add_executable(mini-compatibility "${tests}/mini_compatibility.cpp")
    target_link_libraries(mini-compatibility PRIVATE SignalKMini::nmea0183 SignalKMini::gpsd)
    target_compile_features(mini-compatibility PRIVATE cxx_std_20)
    add_test(NAME vessel-mini-compatibility COMMAND mini-compatibility)
    add_executable(vessel-replay "${tests}/replay.cpp")
    target_link_libraries(vessel-replay PRIVATE VesselDataService)
    add_test(NAME vessel-replay COMMAND vessel-replay)
    add_executable(vessel-traffic "${tests}/traffic.cpp")
    target_link_libraries(vessel-traffic PRIVATE VesselDataService SignalKMini::gpsd)
    add_test(NAME vessel-traffic COMMAND vessel-traffic)
    add_executable(vessel-history "${tests}/history.cpp")
    target_link_libraries(vessel-history PRIVATE VesselDataService)
    add_test(NAME vessel-history COMMAND vessel-history)
    add_executable(vessel-config "${tests}/config.cpp")
    target_link_libraries(vessel-config PRIVATE VesselDataService)
    add_test(NAME vessel-config COMMAND vessel-config)
    add_executable(vessel-peers "${tests}/peers.cpp")
    target_link_libraries(vessel-peers PRIVATE VesselDataService SignalKMini::nmea0183)
    add_test(NAME vessel-peers COMMAND vessel-peers)
    add_executable(vessel-tests "${tests}/service.cpp")
    target_link_libraries(vessel-tests PRIVATE VesselDataService)
    add_test(NAME vessel-service COMMAND vessel-tests)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(vessel-serial "${tests}/serial.cpp")
        target_link_libraries(vessel-serial PRIVATE VesselDataService)
        add_test(NAME vessel-serial COMMAND vessel-serial)
        set_tests_properties(vessel-serial PROPERTIES TIMEOUT 30)
    endif()
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_executable(vessel-connectors "${tests}/connectors.cpp")
        target_link_libraries(vessel-connectors PRIVATE VesselDataService)
        add_test(NAME vessel-connectors COMMAND "${Python3_EXECUTABLE}"
                 "${tests}/connectors.py" $<TARGET_FILE:vessel-connectors>)
        if(TARGET SignalKMini::client)
            add_executable(vessel-remote "${tests}/remote.cpp")
            target_link_libraries(vessel-remote PRIVATE VesselDataService)
            add_test(NAME vessel-remote COMMAND "${Python3_EXECUTABLE}"
                "${tests}/remote.py" $<TARGET_FILE:vessel-remote>)
            set_tests_properties(vessel-remote PROPERTIES TIMEOUT 30)
            foreach(stage discovery rest upgrade)
                add_test(NAME vessel-stall-${stage} COMMAND "${Python3_EXECUTABLE}"
                         "${tests}/connectors.py" $<TARGET_FILE:vessel-connectors> ${stage})
                set_tests_properties(vessel-stall-${stage} PROPERTIES TIMEOUT 30)
            endforeach()
        endif()
        set_tests_properties(vessel-connectors PROPERTIES TIMEOUT 30)
        add_test(NAME gpsd-connection COMMAND "${Python3_EXECUTABLE}"
                 "${tests}/gpsd.py" $<TARGET_FILE:vessel-tests>)
        set_tests_properties(gpsd-connection PROPERTIES TIMEOUT 25)
    endif()
endif()
install(FILES "${signalk_mini_SOURCE_DIR}/LICENSE" DESTINATION share/doc/bbn-chartplotter-front-end
    RENAME SignalKMini-LICENSE COMPONENT helm-runtime)
install(FILES "${arduinojson_SOURCE_DIR}/LICENSE.txt" DESTINATION share/doc/bbn-chartplotter-front-end
    RENAME ArduinoJson-LICENSE COMPONENT helm-runtime)
