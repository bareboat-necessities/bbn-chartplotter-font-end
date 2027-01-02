# The pinned standalone wizard unconditionally calls SDL_Quit. Add a generic
# host hook in the build tree only, leaving local chart checkouts untouched.
find_package(Git REQUIRED)
set(wizard_dir "${CMAKE_CURRENT_BINARY_DIR}/hosted")
set(original "${chart_api_SOURCE_DIR}/src/ui/setup")
configure_file("${original}/wizard.cpp" "${wizard_dir}/wizard.cpp" COPYONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/wizard.patch")
execute_process(COMMAND "${GIT_EXECUTABLE}" apply --no-index "${CMAKE_CURRENT_LIST_DIR}/wizard.patch"
                WORKING_DIRECTORY "${wizard_dir}" COMMAND_ERROR_IS_FATAL ANY)
if(HELM_INSTALLED_SDK)
    # Link the hosted implementation before the SDK's static ChartTools.
    target_sources(helm PRIVATE "${wizard_dir}/wizard.cpp")
    set_source_files_properties("${wizard_dir}/wizard.cpp" PROPERTIES
        COMPILE_DEFINITIONS CHART_API_STANDALONE_SETUP
        INCLUDE_DIRECTORIES "${original};${CMAKE_CURRENT_SOURCE_DIR}/src/ui")
else()
    get_target_property(sources ChartTools SOURCES)
    list(REMOVE_ITEM sources src/ui/setup/wizard.cpp)
    set_property(TARGET ChartTools PROPERTY SOURCES "${sources};${wizard_dir}/wizard.cpp")
    target_include_directories(ChartTools PRIVATE "${original}" "${CMAKE_CURRENT_SOURCE_DIR}/src/ui")
endif()
