cmake_minimum_required(VERSION 3.25)
project(routing-capture LANGUAGES CXX)
if(NOT TARGET CHART_API::ChartEngine)
    find_package(chart_api CONFIG REQUIRED)
endif()
add_executable(routing-capture main.cpp)
target_link_libraries(routing-capture PRIVATE CHART_API::ChartEngineSDL)
target_compile_definitions(routing-capture PRIVATE SDL_MAIN_HANDLED NOMINMAX)
if(COMMAND chart_api_chart_engine_copy_assets)
    chart_api_chart_engine_copy_assets(routing-capture)
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(GDAL REQUIRED IMPORTED_TARGET gdal)
target_link_libraries(routing-capture PRIVATE PkgConfig::GDAL)

target_link_libraries(routing-capture PRIVATE CHART_API::ChartTools)
target_sources(routing-capture PRIVATE
    ../../src/ui/route/planner.cpp
    ../../src/ui/route/actions.cpp
    ../../src/ui/route/touch.cpp
    ../../src/ui/route/console.cpp)
