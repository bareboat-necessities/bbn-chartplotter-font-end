cmake_minimum_required(VERSION 3.25)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(VesselData LANGUAGES C CXX)
    include(CTest)
    include(../../cmake/network.cmake)
endif()
include(FetchContent)
FetchContent_Declare(ArduinoJson
    URL https://codeload.github.com/bblanchon/ArduinoJson/tar.gz/refs/tags/v7.4.3
    URL_HASH SHA256=a2a8a277fc3cd0404499199bf1468682ea3688f354be0eaf6af8648366911257)
FetchContent_Declare(signalk_mini
    URL https://codeload.github.com/bareboat-necessities/signalk-mini/tar.gz/62f2a496c7d2269b04dc39d4a219c599ceb291e2
    URL_HASH SHA256=bce3a1c1e0d54696079fe1a4008c64b52f2527c5d6f249e77fad7edc8d543823)
set(SIGNALK_MINI_JSON ON)
FetchContent_MakeAvailable(ArduinoJson signalk_mini)

add_library(VesselDataService STATIC service.cpp events/mailbox.cpp simulation/demo.cpp
    connections/gpsd/input.cpp connections/gpsd/watch.cpp)
target_compile_features(VesselDataService PUBLIC cxx_std_20)
target_include_directories(VesselDataService PUBLIC ..)
target_link_libraries(VesselDataService PUBLIC SignalKMini::store Threads::Threads
    PRIVATE SignalKMini::gpsd helm-network CURL::libcurl)
if(BUILD_TESTING)
    set(tests "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/vessel_data")
    add_executable(vessel-tests "${tests}/service.cpp")
    target_link_libraries(vessel-tests PRIVATE VesselDataService)
    add_test(NAME vessel-service COMMAND vessel-tests)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME gpsd-connection COMMAND "${Python3_EXECUTABLE}"
                 "${tests}/gpsd.py" $<TARGET_FILE:vessel-tests>)
        set_tests_properties(gpsd-connection PROPERTIES TIMEOUT 25)
    endif()
endif()
install(FILES "${signalk_mini_SOURCE_DIR}/LICENSE" DESTINATION share/doc/bbn-chartplotter-front-end
    RENAME SignalKMini-LICENSE COMPONENT helm-runtime)
install(FILES "${arduinojson_SOURCE_DIR}/LICENSE.txt" DESTINATION share/doc/bbn-chartplotter-front-end
    RENAME ArduinoJson-LICENSE COMPONENT helm-runtime)
