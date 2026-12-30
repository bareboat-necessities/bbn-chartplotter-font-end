cmake_minimum_required(VERSION 3.25)
project(bbn-chartplotter-front-end VERSION 0.1.0 LANGUAGES C CXX)

include(CTest)
include(FetchContent)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Instrument the application and both libraries with the same runtime.
set(FRONTEND_SANITIZER none CACHE STRING "none, address-undefined or thread")
set_property(CACHE FRONTEND_SANITIZER PROPERTY STRINGS none address-undefined thread)
if(NOT FRONTEND_SANITIZER STREQUAL "none")
    if(FRONTEND_SANITIZER STREQUAL "address-undefined")
        set(checks -fsanitize=address,undefined)
    elseif(FRONTEND_SANITIZER STREQUAL "thread")
        set(checks -fsanitize=thread)
    else()
        message(FATAL_ERROR "Unknown sanitizer: ${FRONTEND_SANITIZER}")
    endif()
    add_compile_options(${checks} -fno-omit-frame-pointer -O1 -g1)
    add_link_options(${checks})
endif()

if(WIN32)
    # Keep the native MSVC artifact independent of an installed SDL2 DLL.
    set(SDL_SHARED OFF CACHE BOOL "")
    set(SDL_STATIC ON CACHE BOOL "")
    set(SDL_TEST OFF CACHE BOOL "")
    set(SDL2_DISABLE_INSTALL ON CACHE BOOL "")
    FetchContent_Declare(SDL2
        URL https://www.libsdl.org/release/SDL2-2.32.4.tar.gz
        URL_HASH SHA256=f15b478253e1ff6dac62257ded225ff4e7d0c5230204ac3450f1144ee806f934)
    FetchContent_MakeAvailable(SDL2)
else()
    find_package(SDL2 CONFIG REQUIRED)
endif()

set(CHART_API_BUILD_CHARTPLOTTER OFF)
set(CHART_API_CAMERA_ONLY ON)
set(CHART_API_INSTALL_SDK OFF)
set(CHART_API_BUILD_TESTS ${BUILD_TESTING})
FetchContent_Declare(chart_api
    URL https://codeload.github.com/bareboat-necessities/bbn-chartplotter/tar.gz/6b5288ed37c1115eea13e2ef36731d0ef9b5733c
    URL_HASH SHA256=e824a1472174927ec97c38416f88f41d5da5b83da4a0fb1f6ad2678f7d5264a3)

set(UWD_BUILD_VULKAN OFF)
set(UWD_BUILD_SDL2 ON)
FetchContent_Declare(uwd
    URL https://codeload.github.com/bareboat-necessities/ui-widgets-depot/tar.gz/20f470691e66a61d30bb1aa3c06db4213a76d9da
    URL_HASH SHA256=a631519022a6b2689a561ccf4e2147d693f67fd3e2e4f6fb31547f0e9e9e2aef)
FetchContent_MakeAvailable(chart_api uwd)
include(cmake/uwd-hold-drag.cmake)

add_library(helm STATIC src/helm.cpp src/screens.cpp src/chart.cpp)
target_compile_definitions(helm PUBLIC SDL_MAIN_HANDLED NOMINMAX)
target_link_libraries(helm PUBLIC CHART_API::ChartEngine uwd::sdl2)
if(MSVC)
    target_compile_options(helm PRIVATE /utf-8)
endif()

add_executable(${PROJECT_NAME} src/main.cpp)
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME chartplotter-front-end)
target_link_libraries(${PROJECT_NAME} PRIVATE helm)
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin COMPONENT helm-runtime)

if(BUILD_TESTING)
    add_executable(helm-tests tests/helm.cpp)
    target_include_directories(helm-tests PRIVATE src)
    target_link_libraries(helm-tests PRIVATE helm)
    add_test(NAME helm-interactions COMMAND helm-tests)
    set_tests_properties(helm-interactions PROPERTIES TIMEOUT 60 ENVIRONMENT "SDL_VIDEODRIVER=dummy")
    add_test(NAME frontend-smoke COMMAND ${PROJECT_NAME} --smoke-test)
    set_tests_properties(frontend-smoke PROPERTIES TIMEOUT 15 ENVIRONMENT "SDL_VIDEODRIVER=dummy")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES LICENSE DESTINATION share/doc/${PROJECT_NAME} RENAME copyright
            COMPONENT helm-runtime)
    set(CPACK_GENERATOR DEB)
    set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};helm-runtime;/")
    set(CPACK_PACKAGE_CONTACT "Bareboat Necessities <bareboat-necessities@users.noreply.github.com>")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "BBN Chartplotter Front End - offline helm demo with simulated data")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    include(CPack)
endif()
